// Chạy trên ổ C thử nghiệm riêng, không cài dịch vụ lên Windows thật.
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <mmsystem.h>
#include <msi.h>
#include <wincrypt.h>
#include <stdio.h>
#include <string.h>

// mingw chỉ có hằng số, thiếu hai cấu trúc này.
typedef struct { DWORD dwTriggerType, dwAction; GUID *pTriggerSubtype; DWORD cDataItems; void *pDataItems; } VG_TRIGGER;
typedef struct { DWORD cTriggers; VG_TRIGGER *pTriggers; BYTE *pReserved; } VG_TRIGGER_INFO;

static int errors;
#define CHECK(test) do { if (!(test)) { printf("SAI %d %s (%lu)\n",__LINE__,#test,GetLastError()); errors++; } } while (0)
#define FAIL(call,code) do { SetLastError(0); CHECK(!(call) && GetLastError()==(code)); } while (0)
static volatile LONG called;
static DWORD expected=SERVICE_STOPPED;
static void CALLBACK notified(void *data) {
    SERVICE_NOTIFYW *n=data;
    if (n->dwNotificationStatus==0 && n->dwNotificationTriggered==(1u<<(expected-1)) &&
        n->ServiceStatus.dwCurrentState==expected) InterlockedIncrement(&called);
}
static SERVICE_STATUS_HANDLE status;
static HANDLE done;
static void WINAPI control(DWORD cmd) {
    if (cmd!=SERVICE_CONTROL_STOP) return;
    SERVICE_STATUS st={SERVICE_WIN32_OWN_PROCESS,SERVICE_STOPPED,0,0,0,0,0};
    SetServiceStatus(status,&st);
    SetEvent(done);
}
static void WINAPI serve(DWORD argc,LPSTR *argv) {
    if (!argc) return;
    done=CreateEventA(NULL,TRUE,FALSE,NULL);
    status=RegisterServiceCtrlHandlerA(argv[0],control);
    SERVICE_STATUS st={SERVICE_WIN32_OWN_PROCESS,SERVICE_RUNNING,SERVICE_ACCEPT_STOP,0,0,0,0};
    if (done && status && SetServiceStatus(status,&st)) WaitForSingleObject(done,30000);
    if (done) CloseHandle(done);
}
static void internal(SC_HANDLE m) {
    HANDLE pipe=CreateNamedPipeW(L"\\\\.\\pipe\\r18-scm",PIPE_ACCESS_DUPLEX,PIPE_TYPE_MESSAGE,2,512,512,0,NULL);
    CHECK(pipe!=INVALID_HANDLE_VALUE);
    if (pipe!=INVALID_HANDLE_VALUE) {
        DWORD mode=6,flags=0,limit=0;
        FAIL(SetNamedPipeHandleState(pipe,&mode,NULL,NULL),ERROR_INVALID_PARAMETER);
        CHECK(GetNamedPipeInfo(pipe,&flags,NULL,NULL,&limit) && limit==2 &&
              flags==(PIPE_SERVER_END|PIPE_TYPE_MESSAGE));
        CloseHandle(pipe);
    }
    const char *names[]={"AudioSrv","msiserver","CryptSvc","EventLog"};
    FAIL(OpenServiceA(m,"RpcSs",SERVICE_QUERY_STATUS),1060);
    for (int i=0;i<4;i++) {
        SC_HANDLE h=OpenServiceA(m,names[i],SERVICE_START|SERVICE_STOP|SERVICE_QUERY_STATUS);
        CHECK(h!=NULL);
        if (!h) continue;
        SERVICE_STATUS st={0};
        CHECK(QueryServiceStatus(h,&st));
        if (st.dwCurrentState==SERVICE_RUNNING) CHECK(ControlService(h,SERVICE_CONTROL_STOP,&st));
        if (i==0) {
            WAVEFORMATEX format={WAVE_FORMAT_PCM,2,44100,176400,4,16,0};
            CHECK(waveOutOpen(NULL,WAVE_MAPPER,&format,0,0,WAVE_FORMAT_QUERY)==MMSYSERR_NOERROR);
        }
        else if (i==1) (void)MsiQueryProductStateW(L"{00000000-0000-0000-0000-000000000001}");
        else if (i==2) {
            HCERTSTORE store=CertOpenStore(CERT_STORE_PROV_MEMORY,0,0,0,NULL);
            CHECK(store!=NULL);
            if (store) CertCloseStore(store,0);
        } else if (i==3) {
            HANDLE source=RegisterEventSourceA(NULL,"SvcTest");
            LPCSTR msg="dichvu_scm";
            CHECK(source && ReportEventA(source,EVENTLOG_INFORMATION_TYPE,0,42,NULL,1,0,&msg,NULL));
            if (source) DeregisterEventSource(source);
        }
        DWORD size=0;
        SERVICE_STATUS_PROCESS sp={0};
        CHECK(QueryServiceStatusEx(h,0,(BYTE *)&sp,sizeof sp,&size) &&
              sp.dwCurrentState==SERVICE_RUNNING && !sp.dwProcessId);
        FAIL(StartServiceA(h,0,NULL),1056);
        CHECK(ControlService(h,SERVICE_CONTROL_STOP,&st) && st.dwCurrentState==SERVICE_STOPPED);
        CHECK(StartServiceW(h,0,NULL));
        CHECK(ControlService(h,SERVICE_CONTROL_STOP,&st));
        CloseServiceHandle(h);
    }
}
static void locks(SC_HANDLE m) {
    SC_HANDLE limited=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
    QUERY_SERVICE_LOCK_STATUSA a;
    QUERY_SERVICE_LOCK_STATUSW w;
    DWORD size=0;
    FAIL(LockServiceDatabase(limited),5);
    FAIL(QueryServiceLockStatusA(limited,&a,sizeof a,&size),5);
    FAIL(QueryServiceLockStatusW(m,NULL,0,&size),122);
    CHECK(size==sizeof w);
    SC_LOCK key=LockServiceDatabase(m);
    CHECK(key!=NULL);
    CHECK(QueryServiceLockStatusA(m,&a,sizeof a,&size) && !a.fIsLocked);
    CHECK(QueryServiceLockStatusW(m,&w,sizeof w,&size) && !w.fIsLocked);
    CHECK(UnlockServiceDatabase(key));
    FAIL(UnlockServiceDatabase(key),6);
    CloseServiceHandle(limited);
}
int main(int argc,char **argv) {
    if (argc>1 && !strcmp(argv[1],"idle")) {
        puts("ready");
        fflush(stdout);
        Sleep(1000);
        return 0;
    }
    if (argc>1 && !strcmp(argv[1],"serve")) {
        SERVICE_TABLE_ENTRYA table[]={{"VigilSvcExt",serve},{NULL,NULL}};
        return StartServiceCtrlDispatcherA(table) ? 0 : 2;
    }
    SC_HANDLE m=OpenSCManagerA(NULL,NULL,SC_MANAGER_ALL_ACCESS);
    if (!m) return 1;
    if (argc>1 && !strcmp(argv[1],"locked")) {
        DWORD before=GetTickCount();
        FAIL(OpenServiceA(m,"AudioSrv",SERVICE_QUERY_STATUS),ERROR_SERVICE_DATABASE_LOCKED);
        DWORD elapsed=GetTickCount()-before;
        CHECK(elapsed>=4800 && elapsed<5600);
        puts("unlock");
        fflush(stdout);
        CloseServiceHandle(m);
        return errors!=0;
    }
    if (argc>1 && !strcmp(argv[1],"internal")) {
        internal(m);
        CloseServiceHandle(m);
        return errors!=0;
    }
    locks(m);
    internal(m);
    char name[64];
    snprintf(name,sizeof name,"VigilSvcExt%lu",GetCurrentProcessId());
    SC_HANDLE h=CreateServiceA(m,name,NULL,SERVICE_ALL_ACCESS,16,4,1,"unused.exe",NULL,NULL,NULL,NULL,NULL);
    if (!h) { CloseServiceHandle(m); return 1; }
    SC_HANDLE ro=OpenServiceA(m,name,SERVICE_QUERY_STATUS);
    CHECK(ro!=NULL);
    BYTE buf[1024];
    DWORD need=0,on=1;
    FAIL(StartServiceA(h,0,NULL),1058);
    FAIL(ChangeServiceConfig2W(ro,3,&on),5);
    FAIL(QueryServiceConfig2A(ro,4,buf,sizeof buf,&need),5);
    DWORD sid=3, saved=0;
    CHECK(ChangeServiceConfig2A(h,5,&sid));
    sid=2;
    FAIL(ChangeServiceConfig2W(h,5,&sid),87);
    CHECK(QueryServiceConfig2W(h,5,(BYTE *)&saved,4,&need) && saved==3);
    sid=0;
    CHECK(ChangeServiceConfig2W(h,5,&sid));
    for (DWORD level=3;level<=4;level++) {
        CHECK(ChangeServiceConfig2A(h,level,&on));
        FAIL(QueryServiceConfig2W(h,level,NULL,0,&need),122);
        CHECK(need==4);
        memset(buf,0xcc,sizeof buf);
        CHECK(QueryServiceConfig2W(h,level,buf,4,&need) && buf[0]==1 && buf[4]==0xcc);
    }
    SC_ACTION restart={SC_ACTION_RESTART,500};
    SERVICE_FAILURE_ACTIONSW fa={30,NULL,NULL,1,&restart};
    SC_HANDLE change=OpenServiceA(m,name,SERVICE_CHANGE_CONFIG);
    FAIL(ChangeServiceConfig2W(change,2,&fa),5);
    CHECK(ChangeServiceConfig2W(h,2,&fa));
    SERVICE_FAILURE_ACTIONSA *result=(void *)buf;
    CHECK(QueryServiceConfig2A(h,2,buf,sizeof buf,&need) && result->cActions==1 &&
          result->lpsaActions[0].Type==SC_ACTION_RESTART && result->lpsaActions[0].Delay==500);
    GUID guid={123,0,0,{0}};
    VG_TRIGGER trigger={20,1,&guid,0,NULL};
    VG_TRIGGER_INFO info={1,&trigger,NULL};
    CHECK(ChangeServiceConfig2W(h,8,&info));
    VG_TRIGGER_INFO *got=(void *)buf;
    CHECK(QueryServiceConfig2W(h,8,buf,sizeof buf,&need) && got->cTriggers==1 &&
          !memcmp(got->pTriggers->pTriggerSubtype,&guid,sizeof guid));
    SERVICE_NOTIFYW n={0};
    n.dwVersion=2;
    n.pfnNotifyCallback=notified;
    CHECK(NotifyServiceStatusChangeW(change,SERVICE_NOTIFY_STOPPED,&n)==5);
    CHECK(NotifyServiceStatusChangeW(ro,SERVICE_NOTIFY_STOPPED,&n)==0);
    CHECK(SleepEx(2000,TRUE)==WAIT_IO_COMPLETION && called==1);
    char exe[1024],image[1100];
    DWORD len=GetModuleFileNameA(NULL,exe,sizeof exe);
    if (len && len<sizeof exe) {
        snprintf(image,sizeof image,"\"%s\" serve",exe);
        CHECK(ChangeServiceConfigA(h,16,3,1,image,NULL,NULL,NULL,NULL,NULL,NULL));
        expected=SERVICE_RUNNING;
        CHECK(!NotifyServiceStatusChangeW(ro,SERVICE_NOTIFY_RUNNING,&n));
        HMODULE adv=GetModuleHandleA("advapi32.dll");
        ULONG (WINAPI *reg)(const GUID *,void *,void *,ULONGLONG *)=(void *)GetProcAddress(adv,"EventRegister");
        ULONG (WINAPI *emit)(ULONGLONG,void *,ULONG,void *)=(void *)GetProcAddress(adv,"EventWrite");
        ULONG (WINAPI *unreg)(ULONGLONG)=(void *)GetProcAddress(adv,"EventUnregister");
        if (!reg || !emit || !unreg) return 2;
        ULONGLONG provider=0,desc[2]={0};
        guid.Data1++;
        CHECK(!reg(&guid,NULL,NULL,&provider));
        CHECK(!emit(provider,desc,0,NULL));
        SERVICE_STATUS inactive={0};
        CHECK(QueryServiceStatus(h,&inactive) && inactive.dwCurrentState==SERVICE_STOPPED);
        CHECK(!unreg(provider));
        guid.Data1--;
        CHECK(!reg(&guid,NULL,NULL,&provider));
        CHECK(!emit(provider,desc,0,NULL));
        CHECK(!unreg(provider));
        VG_TRIGGER_INFO clear={0};
        CHECK(ChangeServiceConfig2W(h,8,&clear));
        CHECK(SleepEx(5000,TRUE)==WAIT_IO_COMPLETION && called==2);
        SERVICE_STATUS_PROCESS sp={0};
        CHECK(QueryServiceStatusEx(h,0,(BYTE *)&sp,sizeof sp,&need) && sp.dwProcessId);
        HANDLE process=OpenProcess(PROCESS_TERMINATE,FALSE,sp.dwProcessId);
        expected=SERVICE_STOPPED;
        CHECK(!NotifyServiceStatusChangeW(ro,SERVICE_NOTIFY_STOPPED,&n));
        CHECK(process && TerminateProcess(process,77));
        if (process) CloseHandle(process);
        CHECK(SleepEx(5000,TRUE)==WAIT_IO_COMPLETION && called==3);
        expected=SERVICE_RUNNING;
        CHECK(!NotifyServiceStatusChangeW(ro,SERVICE_NOTIFY_RUNNING,&n));
        CHECK(SleepEx(5000,TRUE)==WAIT_IO_COMPLETION && called==4);
        SERVICE_STATUS st={0};
        CHECK(ControlService(h,SERVICE_CONTROL_STOP,&st));
    } else CHECK(0);
    FAIL(QueryServiceObjectSecurity(ro,4,NULL,0,&need),5);
    FAIL(QueryServiceObjectSecurity(h,4,NULL,0,&need),122);
    CHECK(need>=20 && need<=sizeof buf && QueryServiceObjectSecurity(h,4,buf,need,&need));
    ACL acl;
    SECURITY_DESCRIPTOR sd;
    CHECK(InitializeAcl(&acl,sizeof acl,ACL_REVISION));
    CHECK(InitializeSecurityDescriptor(&sd,1) && SetSecurityDescriptorDacl(&sd,TRUE,&acl,FALSE));
    FAIL(SetServiceObjectSecurity(ro,4,&sd),5);
    CHECK(SetServiceObjectSecurity(h,4,&sd));
    FAIL(OpenServiceA(m,name,SERVICE_START),5);
    CHECK(DeleteService(h));
    if (ro) CloseServiceHandle(ro);
    if (change) CloseServiceHandle(change);
    CloseServiceHandle(h);
    CloseServiceHandle(m);
    printf("dichvu_scm: %d sai\n",errors);
    return errors!=0;
}
