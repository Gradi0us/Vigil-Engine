// Tự cài hai bản của EXE này trong ổ C: thử nghiệm của Vigil.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int total, bad;
static void check(int ok, const char *name, int line) {
    DWORD e=GetLastError();
    total++;
    if (!ok) { bad++; printf("SAI %s (dòng %d, LastError %lu)\n",name,line,e); }
}
#define T(name,cond) check(!!(cond),name,__LINE__)
#define FAILS(name,call,e) do { SetLastError(0); int r=!!(call); T(name,!r && GetLastError()==(e)); } while (0)

static SERVICE_STATUS_HANDLE status_handle;
static DWORD dispatcher_tid;
static volatile LONG done;
static void report(DWORD state) {
    SERVICE_STATUS st={0};
    st.dwServiceType=SERVICE_WIN32_OWN_PROCESS;
    st.dwCurrentState=state;
    if (state!=SERVICE_STOPPED) st.dwControlsAccepted=SERVICE_ACCEPT_STOP|SERVICE_ACCEPT_PAUSE_CONTINUE;
    if (!SetServiceStatus(status_handle,&st)) ExitProcess(12);
}
static void WINAPI handler(DWORD cmd) {
    if (cmd==SERVICE_CONTROL_PAUSE) report(SERVICE_PAUSED);
    if (cmd==SERVICE_CONTROL_CONTINUE) report(SERVICE_RUNNING);
    if (cmd==SERVICE_CONTROL_STOP) { report(SERVICE_STOPPED); InterlockedExchange(&done,1); }
}
static DWORD WINAPI handler_ex(DWORD cmd,DWORD event,void *data,void *ctx) {
    (void)event; (void)data;
    if (ctx!=&dispatcher_tid) return ERROR_INVALID_PARAMETER;
    handler(cmd);
    return 0;
}
static void serve(void) {
    if (!status_handle || GetCurrentThreadId()==dispatcher_tid) ExitProcess(11);
    report(SERVICE_RUNNING);
    for (int i=0;i<6000 && !done;i++) Sleep(10);
}
static void WINAPI main_a(DWORD argc,LPSTR *argv) {
    if (argc!=1) ExitProcess(13);
    status_handle=RegisterServiceCtrlHandlerA(argv[0],handler);
    if (!strcmp(argv[0],"VigilAutoTestBase")) Sleep(10000);
    serve();
}
static void WINAPI main_w(DWORD argc,LPWSTR *argv) {
    if (argc!=2 || wcscmp(argv[1],L"tham so")) ExitProcess(14);
    status_handle=RegisterServiceCtrlHandlerExW(argv[0],handler_ex,&dispatcher_tid);
    serve();
}
static int wait_state(SC_HANDLE h,DWORD state) {
    SERVICE_STATUS st;
    for (int i=0;i<2000;i++) {
        if (!QueryServiceStatus(h,&st)) return 0;
        if (st.dwCurrentState==state) return 1;
        Sleep(10);
    }
    return 0;
}
static BOOL dependencies(SC_HANDLE h,const char *deps) {
    return ChangeServiceConfigA(h,SERVICE_NO_CHANGE,SERVICE_NO_CHANGE,SERVICE_NO_CHANGE,
                                NULL,NULL,NULL,deps,NULL,NULL,NULL);
}
static int auto_test(int mode) {
    int install=mode==1;
    SC_HANDLE m=OpenSCManagerA(NULL,NULL,SC_MANAGER_ALL_ACCESS);
    if (!m) return 1;
    char exe[1024],image[1100];
    GetModuleFileNameA(NULL,exe,sizeof exe);
    snprintf(image,sizeof image,"\"%s\" a",exe);
    const char *names[]={"VigilAutoTestBase","VigilAutoTestChild"};
    for (int i=0;i<2;i++) {
        SC_HANDLE h=install?CreateServiceA(m,names[i],NULL,SERVICE_ALL_ACCESS,16,
            i?SERVICE_AUTO_START:SERVICE_DEMAND_START,1,image,NULL,NULL,i?"VigilAutoTestBase\0":NULL,NULL,NULL):
            OpenServiceA(m,names[1-i],SERVICE_ALL_ACCESS);
        T("AUTO_START handle",h);
        if (!h) continue;
        if (mode==2) {
            Sleep(100);
            SERVICE_STATUS st;
            T("AUTO_START off",QueryServiceStatus(h,&st) && st.dwCurrentState==SERVICE_STOPPED);
        } else if (!install) {
            T("AUTO_START running",wait_state(h,SERVICE_RUNNING));
            T("AUTO_START cleanup",DeleteService(h));
        }
        CloseServiceHandle(h);
    }
    CloseServiceHandle(m);
    return bad!=0;
}
int main(int argc,char **argv) {
    if (argc>1 && !strcmp(argv[1],"auto-install")) return auto_test(1);
    if (argc>1 && !strcmp(argv[1],"auto-off")) return auto_test(2);
    if (argc>1 && !strcmp(argv[1],"auto-check")) {
        puts("auto-ready");
        fflush(stdout);
        return auto_test(0);
    }
    SERVICE_TABLE_ENTRYA ta[]={{"VigilA",main_a},{NULL,NULL}};
    SERVICE_TABLE_ENTRYW tw[]={{L"VigilW",main_w},{NULL,NULL}};
    dispatcher_tid=GetCurrentThreadId();
    if (argc>1 && !strcmp(argv[1],"exit")) return 17;
    if (argc>1) return (argv[1][0]=='a' ? StartServiceCtrlDispatcherA(ta) : StartServiceCtrlDispatcherW(tw)) ? 0 : 10;
    FAILS("chạy thường A",StartServiceCtrlDispatcherA(ta),1063);
    FAILS("chạy thường W",StartServiceCtrlDispatcherW(tw),1063);
    char exe[1024],image[1100],base[64]={0},child[64]={0},title[80],name[128];
    WCHAR wide[64],line[1100],label[80];
    DWORD pid=GetCurrentProcessId();
    snprintf(base,sizeof base,"VigilBase%lu",pid);
    snprintf(child,sizeof child,"VigilChild%lu",pid);
    snprintf(title,sizeof title,"Vigil Test %lu",pid);
    MultiByteToWideChar(CP_UTF8,0,child,-1,wide,64);
    MultiByteToWideChar(CP_UTF8,0,title,-1,label,80);
    T("đường dẫn",GetModuleFileNameA(NULL,exe,sizeof exe));
    snprintf(image,sizeof image,"\"%s\" w",exe);
    MultiByteToWideChar(CP_UTF8,0,image,-1,line,1100);
    snprintf(image,sizeof image,"\"%s\" a",exe);
    SC_HANDLE m=OpenSCManagerW(NULL,NULL,SC_MANAGER_ALL_ACCESS);
    SC_HANDLE a=CreateServiceA(m,base,NULL,SERVICE_ALL_ACCESS,16,3,1,image,NULL,NULL,NULL,NULL,NULL);
    SC_HANDLE b=CreateServiceW(m,wide,label,SERVICE_ALL_ACCESS,16,3,1,line,NULL,NULL,NULL,NULL,NULL);
    T("mở SCM",m);
    T("tạo A",a);
    T("tạo W",b);
    if (!m || !a || !b) goto cleanup;
    char path[256];
    snprintf(path,sizeof path,"SYSTEM\\CurrentControlSet\\Services\\%s",base);
    HKEY key=NULL;
    DWORD type=0,kind=0,size=sizeof type;
    T("registry Type",!RegOpenKeyExA(HKEY_LOCAL_MACHINE,path,0,KEY_READ,&key) &&
      !RegQueryValueExA(key,"Type",NULL,&kind,(BYTE *)&type,&size) && kind==REG_DWORD && type==SERVICE_WIN32_OWN_PROCESS);
    if (key) RegCloseKey(key);
    char driver[80];
    snprintf(driver,sizeof driver,"VigilDriver%lu",pid);
    SC_HANDLE drv=CreateServiceA(m,driver,NULL,SERVICE_ALL_ACCESS,SERVICE_KERNEL_DRIVER,SERVICE_DEMAND_START,
                                 SERVICE_ERROR_NORMAL,"C:\\VigilTest.sys",NULL,NULL,NULL,NULL,NULL);
    T("lưu driver",drv);
    if (drv) {
        FAILS("không chạy driver",StartServiceA(drv,0,NULL),ERROR_NOT_SUPPORTED);
        T("gỡ driver",DeleteService(drv) && CloseServiceHandle(drv));
    }
    FAILS("trùng tên",CreateServiceA(m,base,NULL,SERVICE_ALL_ACCESS,16,3,1,image,NULL,NULL,NULL,NULL,NULL),1073);
    SC_HANDLE ro=OpenServiceW(m,wide,SERVICE_QUERY_STATUS);
    T("mở chỉ đọc",ro);
    FAILS("thiếu quyền",StartServiceA(ro,0,NULL),5);
    T("đóng",CloseServiceHandle(ro));
    SERVICE_STATUS st;
    FAILS("handle đã đóng",QueryServiceStatus(ro,&st),6);
    DWORD n=sizeof name,count=0;
    T("tên hiển thị",GetServiceDisplayNameA(m,child,name,&n) && !strcmp(name,title));
    n=sizeof name;
    T("tên khóa",GetServiceKeyNameA(m,title,name,&n) && !strcmp(name,child));
    T("tạo vòng",dependencies(a,child) && dependencies(b,base));
    FAILS("vòng phụ thuộc",StartServiceA(a,0,NULL),1059);
    T("bỏ vòng",dependencies(a,"\0"));
    char early[1100];
    snprintf(early,sizeof early,"\"%s\" exit",exe);
    T("đổi đường dẫn",ChangeServiceConfigA(a,SERVICE_NO_CHANGE,SERVICE_NO_CHANGE,SERVICE_NO_CHANGE,
                                        early,NULL,NULL,NULL,NULL,NULL,NULL));
    DWORD before=GetTickCount();
    FAILS("thoát trước dispatcher",StartServiceA(a,0,NULL),ERROR_PROCESS_ABORTED);
    T("nhả người chờ",GetTickCount()-before<30000 && wait_state(a,SERVICE_STOPPED));
    T("khôi phục đường dẫn",ChangeServiceConfigA(a,SERVICE_NO_CHANGE,SERVICE_NO_CHANGE,SERVICE_NO_CHANGE,
                                            image,NULL,NULL,NULL,NULL,NULL,NULL));
    BYTE buf[4096];
    QUERY_SERVICE_CONFIGW *q=(void *)buf;
    FAILS("đo cấu hình",QueryServiceConfigW(b,NULL,0,&n),122);
    T("cấu hình W",n<=sizeof buf && QueryServiceConfigW(b,q,n,&n) && !wcscmp(q->lpDisplayName,label) && *q->lpDependencies);
    SERVICE_DESCRIPTIONW desc={L"thu dich vu"};
    T("đổi mô tả",ChangeServiceConfig2W(b,1,&desc));
    SERVICE_DESCRIPTIONA *description=(void *)buf;
    T("đọc mô tả",QueryServiceConfig2A(b,1,buf,sizeof buf,&n) && description->lpDescription &&
      !strcmp(description->lpDescription,"thu dich vu"));
    SC_ACTION act={SC_ACTION_NONE,123};
    SERVICE_FAILURE_ACTIONSA fa={60,NULL,NULL,1,&act};
    T("đổi FailureActions",ChangeServiceConfig2A(a,2,&fa));
    SERVICE_FAILURE_ACTIONSW *out=(void *)buf;
    T("đọc FailureActions",QueryServiceConfig2W(a,2,buf,sizeof buf,&n) && out->cActions==1 && out->lpsaActions[0].Delay==123);
    LPCWSTR args[]={L"tham so"};
    T("khởi động",StartServiceW(b,1,args));
    T("dịch vụ nền",wait_state(a,SERVICE_RUNNING));
    T("đang chạy",wait_state(b,SERVICE_RUNNING));
    FAILS("đang bị cần",ControlService(a,SERVICE_CONTROL_STOP,&st),1051);
    T("liệt kê phụ thuộc",EnumDependentServicesA(a,SERVICE_ACTIVE,(void *)buf,sizeof buf,&n,&count) && count==1 &&
      !strcmp(((ENUM_SERVICE_STATUSA *)buf)->lpServiceName,child));
    T("liệt kê đang chạy",EnumServicesStatusExW(m,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_ACTIVE,buf,sizeof buf,&n,&count,NULL,NULL) && count>=2);
    T("tạm dừng",ControlService(b,SERVICE_CONTROL_PAUSE,&st) && wait_state(b,SERVICE_PAUSED));
    T("tiếp tục",ControlService(b,SERVICE_CONTROL_CONTINUE,&st) && wait_state(b,SERVICE_RUNNING));
    SERVICE_CONTROL_STATUS_REASON_PARAMSW reason={0};
    reason.dwReason=SERVICE_STOP_REASON_FLAG_PLANNED|SERVICE_STOP_REASON_MAJOR_OTHER|SERVICE_STOP_REASON_MINOR_OTHER;
    T("dừng",ControlServiceExW(b,SERVICE_CONTROL_STOP,1,&reason) && wait_state(b,SERVICE_STOPPED));
    SERVICE_STATUS_PROCESS sp={0};
    T("PID",QueryServiceStatusEx(a,SC_STATUS_PROCESS_INFO,(void *)&sp,sizeof sp,&n) && sp.dwProcessId);
    HANDLE process=OpenProcess(PROCESS_TERMINATE,FALSE,sp.dwProcessId);
    T("chết ngang",process && TerminateProcess(process,77) && wait_state(a,SERVICE_STOPPED));
    if (process) CloseHandle(process);
    T("chạy lại A",StartServiceA(a,0,NULL) && wait_state(a,SERVICE_RUNNING));
    T("dừng A",ControlService(a,SERVICE_CONTROL_STOP,&st) && wait_state(a,SERVICE_STOPPED));
    ro=OpenServiceA(m,child,SERVICE_QUERY_STATUS);
    T("đánh dấu xóa",ro && DeleteService(b) && CloseServiceHandle(b));
    b=NULL;
    FAILS("chưa đóng hết",OpenServiceA(m,child,4),1072);
    T("đóng cuối",CloseServiceHandle(ro));
    FAILS("đã xóa",OpenServiceW(m,wide,4),1060);
cleanup:
    if (b) { ControlService(b,1,&st); DeleteService(b); CloseServiceHandle(b); }
    if (a) { ControlService(a,1,&st); T("xóa A",DeleteService(a)); CloseServiceHandle(a); }
    if (m) CloseServiceHandle(m);
    printf("dichvu: %d phép thử, %d sai\n",total,bad);
    return bad!=0;
}
