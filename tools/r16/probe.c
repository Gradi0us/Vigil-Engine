#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <psapi.h>
#include <setupapi.h>
#include <winternl.h>
#include <cfgmgr32.h>
#include <string.h>
typedef LONG (NTAPI *Ioctl)(HANDLE,HANDLE,void*,void*,IO_STATUS_BLOCK*,ULONG,void*,ULONG,void*,ULONG);

static void emit(const char *key, int ok, DWORD err) {
    printf("%s=%s%lu\n", key, ok ? "OK:" : "ERR:", ok ? 0UL : err);
}
int main(void) {
    char names[4096];
    DWORD n=0;
    int ok=QueryDosDeviceA("C:",names,sizeof names)!=0;
    emit("dos_volume",ok,GetLastError());
    ok=GetDriveTypeA("C:\\")==DRIVE_FIXED;
    printf("fixed_volume=%d\n",ok);
    ok=EnumDeviceDrivers(NULL,0,&n);
    emit("enum_drivers",ok,GetLastError());
    if(ok) printf("driver_count=%lu\n",n/(DWORD)sizeof(void*));
    HDEVINFO set=SetupDiGetClassDevsA(NULL,NULL,NULL,DIGCF_PRESENT|DIGCF_ALLCLASSES);
    emit("setup_present",set!=INVALID_HANDLE_VALUE,GetLastError());
    if(set!=INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA dev={0}; dev.cbSize=sizeof dev;
        ok=SetupDiEnumDeviceInfo(set,0,&dev);
        emit("setup_first",ok,GetLastError());
        if(ok){
            ok=SetupDiGetDeviceInstanceIdA(set,&dev,names,sizeof names,&n);
            emit("setup_instance",ok,GetLastError());
            ULONG status=0,problem=0,len=0;
            printf("pnp_status=%lu\n",CM_Get_DevNode_Status(&status,&problem,dev.DevInst,0));
            printf("pnp_size=%lu\n",CM_Get_Device_ID_Size(&len,dev.DevInst,0));
            printf("pnp_id=%lu\n",CM_Get_Device_IDA(dev.DevInst,names,sizeof names,0));
            printf("pnp_length_valid=%d\n",len>0 && len==strlen(names));
            printf("pnp_invalid_flags=%lu\n",CM_Get_DevNode_Status(&status,&problem,dev.DevInst,0xffffffff));
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    const char *path[]={"\\\\.\\C:","\\\\.\\PhysicalDrive0","\\\\.\\NUL"};
    for(int i=0;i<3;i++) {
        HANDLE h=CreateFileA(path[i],0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
        emit(i==0?"volume_open":i==1?"disk_open":"null_open",h!=INVALID_HANDLE_VALUE,GetLastError());
        if(h==INVALID_HANDLE_VALUE) continue;
        BOOL on=FALSE;
        ok=GetDevicePowerState(h,&on);
        emit(i==0?"volume_power":i==1?"disk_power":"null_power",ok,GetLastError());
        STORAGE_DEVICE_NUMBER number={0};
        ok=DeviceIoControl(h,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,&number,sizeof number,&n,NULL);
        emit(i==0?"volume_number":i==1?"disk_number":"null_reject_number",ok,GetLastError());
        if(i<2){
            const char *name=i?"disk":"volume";
            Ioctl nt=(Ioctl)(void*)GetProcAddress(GetModuleHandleA("ntdll.dll"),"NtDeviceIoControlFile");
            if(!nt) return 2;
            if(ok) printf("%s_number_bytes=%lu\n",name,n);
            for(DWORD size=0;size<=13;size++){
                unsigned char data[16];
                memset(data,0xaa,sizeof data);
                n=0;
                ok=DeviceIoControl(h,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,data,size,&n,NULL);
                DWORD error=ok?0:GetLastError();
                printf("%s_size_%lu=error:%lu,bytes:%lu,changed:%d\n",name,size,error,n,data[0]!=0xaa);
                IO_STATUS_BLOCK io={0};
                io.Status=0x12345678;
                io.Information=1234;
                memset(data,0xaa,sizeof data);
                LONG st=nt(h,NULL,NULL,NULL,&io,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,data,size);
                printf("%s_nt_%lu=return:%08lx,status:%08lx,info:%llu,changed:%d\n",name,size,(unsigned long)st,(unsigned long)io.Status,(unsigned long long)io.Information,data[0]!=0xaa);
            }
        }
        CloseHandle(h);
    }
    BOOL bogus=FALSE;
    ok=GetDevicePowerState(INVALID_HANDLE_VALUE,&bogus);
    emit("invalid_power",ok,GetLastError());
    HANDLE h=CreateFileA(path[0],0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,NULL);
    emit("async_open",h!=INVALID_HANDLE_VALUE,GetLastError());
    if(h!=INVALID_HANDLE_VALUE){
        HANDLE port=CreateIoCompletionPort(h,NULL,42,0);
        emit("iocp_attach",port!=NULL,GetLastError());
        OVERLAPPED ov={0},*completed=NULL; ULONG_PTR key=0;
        ov.hEvent=CreateEventA(NULL,TRUE,FALSE,NULL);
        STORAGE_DEVICE_NUMBER out={0};
        ok=DeviceIoControl(h,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,&out,sizeof out,NULL,&ov);
        DWORD err=GetLastError();
        emit("async_submit",ok||err==ERROR_IO_PENDING,err);
        if(ok||err==ERROR_IO_PENDING) {
            ok=GetOverlappedResult(h,&ov,&n,TRUE);
            emit("async_result",ok,GetLastError());
            printf("async_size_ok=%d\n",ok && n==sizeof out);
            printf("async_event=%d\n",WaitForSingleObject(ov.hEvent,1000)==WAIT_OBJECT_0);
            if(port){
                ok=GetQueuedCompletionStatus(port,&n,&key,&completed,1000);
                emit("iocp_receive",ok,GetLastError());
                printf("iocp_match=%d\n",ok&&key==42&&completed==&ov&&n==sizeof out);
                ok=CancelIoEx(h,&ov);
                emit("cancel_completed",ok,GetLastError());
                ResetEvent(ov.hEvent);
                n=0;
                ok=DeviceIoControl(h,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,&out,8,&n,&ov);
                err=ok?0:GetLastError();
                if(!ok&&err==ERROR_IO_PENDING){
                    ok=GetOverlappedResult(h,&ov,&n,TRUE);
                    err=ok?0:GetLastError();
                }
                printf("async_short8=error:%lu,bytes:%lu\n",err,n);
                n=0;completed=NULL;
                ok=GetQueuedCompletionStatus(port,&n,&key,&completed,500);
                err=ok?0:GetLastError();
                printf("iocp_short8=error:%lu,bytes:%lu,matched:%d\n",err,n,completed==&ov);
            }
        }
        CloseHandle(ov.hEvent);
        if(port) CloseHandle(port);
        CloseHandle(h);
    }
    puts("PROBE_COMPLETE");
    return 0;
}
