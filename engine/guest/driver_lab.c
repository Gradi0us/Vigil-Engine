#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {printf("FAIL line=%d error=%lu\n",__LINE__,GetLastError()); return 1;} } while(0)
#define OP(n) CTL_CODE(FILE_DEVICE_UNKNOWN,n,METHOD_BUFFERED,FILE_READ_ACCESS|FILE_WRITE_ACCESS)
#include <winioctl.h>

int main(int argc,char **argv) {
    BOOL enabled=argc>1 && !strcmp(argv[1],"lab");
    SC_HANDLE m=OpenSCManagerW(NULL,NULL,SC_MANAGER_ALL_ACCESS);
    CHECK(m);
    SC_HANDLE s=CreateServiceW(m,L"VigilLabEcho",NULL,SERVICE_ALL_ACCESS,SERVICE_KERNEL_DRIVER,
        SERVICE_DEMAND_START,SERVICE_ERROR_NORMAL,L"VigilLabEcho.sys",NULL,NULL,NULL,NULL,NULL);
    if (!enabled) CHECK(!s && GetLastError()==ERROR_ACCESS_DENIED);
    else {
        CHECK(s);
        SERVICE_STATUS st;
        CHECK(QueryServiceStatus(s,&st) && st.dwCurrentState==SERVICE_STOPPED);
        CHECK(!StartServiceW(s,0,NULL) && GetLastError()==ERROR_NOT_SUPPORTED);
        DWORD required=0;
        CHECK(!QueryServiceConfigW(s,NULL,0,&required) && GetLastError()==ERROR_INSUFFICIENT_BUFFER);
        CHECK(required>sizeof(QUERY_SERVICE_CONFIGW) && required<1024);
        union { QUERY_SERVICE_CONFIGA a; QUERY_SERVICE_CONFIGW w; BYTE bytes[1024]; } cfg;
        CHECK(QueryServiceConfigW(s,&cfg.w,required,&required));
        CHECK(cfg.w.dwStartType==SERVICE_DEMAND_START && cfg.w.dwServiceType==SERVICE_KERNEL_DRIVER);
        CHECK(!wcscmp(cfg.w.lpBinaryPathName,L"VigilLabEcho.sys") && !wcscmp(cfg.w.lpDisplayName,L"VigilLabEcho"));
        SC_HANDLE observer=OpenServiceA(m,"vigillabecho",SERVICE_QUERY_CONFIG);
        CHECK(observer);
        CHECK(!ChangeServiceConfigA(observer,SERVICE_NO_CHANGE,SERVICE_DISABLED,SERVICE_NO_CHANGE,
            NULL,NULL,NULL,NULL,NULL,NULL,NULL) && GetLastError()==ERROR_ACCESS_DENIED);
        CHECK(ChangeServiceConfigA(s,SERVICE_NO_CHANGE,SERVICE_DISABLED,SERVICE_ERROR_IGNORE,
            "Second.sys","Sample",NULL,NULL,NULL,NULL,"Device Sample"));
        CHECK(!StartServiceW(s,0,NULL) && GetLastError()==ERROR_SERVICE_DISABLED);
        CHECK(QueryServiceConfigA(observer,&cfg.a,sizeof cfg,&required));
        CHECK(!strcmp(cfg.a.lpBinaryPathName,"Second.sys") && !strcmp(cfg.a.lpDisplayName,"Device Sample"));
        CHECK(!strcmp(cfg.a.lpLoadOrderGroup,"Sample") && cfg.a.dwStartType==SERVICE_DISABLED);
        CHECK(DeleteService(s) && CloseServiceHandle(s));
        CHECK(!OpenServiceW(m,L"VigilLabEcho",SERVICE_QUERY_STATUS) && GetLastError()==ERROR_SERVICE_MARKED_FOR_DELETE);
        CHECK(CloseServiceHandle(observer));
        CHECK(!OpenServiceW(m,L"VigilLabEcho",SERVICE_QUERY_STATUS) && GetLastError()==ERROR_SERVICE_DOES_NOT_EXIST);
    }
    CHECK(CloseServiceHandle(m));
    HANDLE h=CreateFileW(L"\\\\.\\VigilLabEcho",GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,NULL);
    if (!enabled) { CHECK(h==INVALID_HANDLE_VALUE); puts("PASS disabled"); return 0; }
    CHECK(h!=INVALID_HANDLE_VALUE);
    DWORD got=0,out=0,in=123;
    OVERLAPPED ov={0},aux={0};
    ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    aux.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(ov.hEvent && aux.hEvent);
    CHECK(DeviceIoControl(h,OP(0x840),&in,4,&out,4,&got,&aux) && got==4 && out==123);
    typedef LONG (WINAPI *NtIo)(HANDLE,HANDLE,void*,void*,ULONG_PTR*,ULONG,void*,ULONG,void*,ULONG);
    NtIo ntio=(NtIo)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtDeviceIoControlFile");
    ULONG_PTR iosb[2]={1,0};
    out=0;
    CHECK(ntio && !ntio(h,NULL,NULL,NULL,iosb,OP(0x840),&in,4,&out,4));
    CHECK(!iosb[0] && iosb[1]==4 && out==123);
    CHECK(!DeviceIoControl(h,OP(0x842),NULL,0,NULL,0,&got,&ov) && GetLastError()==ERROR_IO_PENDING);
    CHECK(WaitForSingleObject(ov.hEvent,5)==WAIT_TIMEOUT);
    CHECK(CancelIoEx(h,&ov));
    CHECK(WaitForSingleObject(ov.hEvent,500)==WAIT_OBJECT_0);
    CHECK(!GetOverlappedResult(h,&ov,&got,FALSE) && GetLastError()==ERROR_OPERATION_ABORTED);
    CHECK(!DeviceIoControl(h,OP(0x842),NULL,0,NULL,0,&got,&ov) && GetLastError()==ERROR_IO_PENDING);
    CHECK(DeviceIoControl(h,OP(0x844),NULL,0,&out,4,&got,&aux) && out==1);
    CHECK(DeviceIoControl(h,OP(0x843),NULL,0,NULL,0,&got,&aux));
    CHECK(GetOverlappedResult(h,&ov,&got,FALSE) && !got);
    CHECK(!DeviceIoControl(h,OP(0x842),NULL,0,NULL,0,&got,&ov) && GetLastError()==ERROR_IO_PENDING);
    HANDLE copy=NULL;
    CHECK(DuplicateHandle(GetCurrentProcess(),ov.hEvent,GetCurrentProcess(),&copy,0,FALSE,DUPLICATE_SAME_ACCESS));
    CHECK(CloseHandle(ov.hEvent));
    CHECK(CloseHandle(h));
    CHECK(WaitForSingleObject(copy,500)==WAIT_OBJECT_0 && ov.Internal==0xc0000120u);
    CHECK(CloseHandle(copy) && CloseHandle(aux.hEvent));
    puts("PASS SCM echo timeout cancel release");
    return 0;
}
