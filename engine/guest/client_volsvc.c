// Compare volume enumeration, MULTI_SZ boundaries and a read-only IOCTL.
// No drive identifiers or device names are emitted.
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsvc.h>
#include <winioctl.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
static int checks,failed;
#define TEST(x) do { ++checks; if (!(x)) { printf("FAIL line=%d err=%lu\n",__LINE__,GetLastError()); ++failed; } } while(0)

static void test_paths(void) {
    WCHAR volume[100]={0}, paths[4096]={0};
    char narrow[100]={0};
    TEST(GetVolumeNameForVolumeMountPointW(L"C:\\",volume,100));
    TEST(GetVolumeNameForVolumeMountPointA("C:\\",narrow,100));
    DWORD n=0;
    BOOL ok=GetVolumePathNamesForVolumeNameW(volume,NULL,0,&n);
    TEST(!ok && GetLastError()==ERROR_MORE_DATA && n>=5);
    if(n<5 || n>=4096) return;
    DWORD size=n;
    memset(paths,0x66,sizeof(paths));
    TEST(GetVolumePathNamesForVolumeNameW(volume,paths,4096,&n));
    TEST(n==size && !paths[size-1] && !paths[size-2] && paths[size]==0x6666);
    if (n!=5 || memcmp(paths,L"C:\\",4*sizeof(WCHAR))) {
        puts("SKIP volume with multiple paths");
        return;
    }
    for(DWORD cap=0;cap<=7;cap++) {
        WCHAR w[10]; char a[10];
        memset(w,0x55,sizeof(w)); memset(a,0x55,sizeof(a));
        DWORD na=999,nw=999;
        BOOL wa=GetVolumePathNamesForVolumeNameW(volume,w,cap,&nw);
        DWORD we=GetLastError();
        BOOL aa=GetVolumePathNamesForVolumeNameA(narrow,a,cap,&na);
        DWORD ae=GetLastError();
        TEST(wa==(cap>=5) && (wa || we==ERROR_MORE_DATA));
        TEST(aa==(cap>=5) && (aa || ae==ERROR_MORE_DATA));
        TEST(wa ? nw==5 : nw>=5);
        TEST(aa ? na>=4 : na>=5);
        TEST(!memcmp(w,paths,(cap<5?cap:5)*sizeof(WCHAR)));
        TEST(w[cap]==0x5555 && a[cap]==0x55);
        if(cap>0) {
            DWORD count=cap-1 < 3 ? cap-1 : 3;
            TEST(!memcmp(a,"C:\\",count) && !a[count]);
            if(cap>=5) TEST(!a[4]);
        }
    }
}
static void test_service(void) {
    SC_HANDLE mgr=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
    TEST(mgr!=NULL);
    if(!mgr) return;
    SC_HANDLE bad=OpenServiceW(mgr,L"VigilMissingTestServiceC27F19",SERVICE_QUERY_STATUS);
    TEST(!bad && GetLastError()==ERROR_SERVICE_DOES_NOT_EXIST);
    if(bad) CloseServiceHandle(bad);
    TEST(CloseServiceHandle(mgr));
}
static void test_device(void) {
    WCHAR name[512];
    TEST(QueryDosDeviceW(L"C:",name,512)>0);
    TEST(GetDriveTypeW(L"C:\\")==DRIVE_FIXED);
    HANDLE vol=CreateFileW(L"\\\\.\\C:",0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
    TEST(vol!=INVALID_HANDLE_VALUE);
    if(vol==INVALID_HANDLE_VALUE) return;
    STORAGE_DEVICE_NUMBER num={0}; DWORD done=0;
    BOOL ok=DeviceIoControl(vol,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,&num,sizeof(num),&done,NULL);
    TEST(ok && done==sizeof(num) && num.DeviceType==FILE_DEVICE_DISK);
    BYTE buf[32], guard[32]; memset(buf,0x55,sizeof(buf)); memcpy(guard,buf,sizeof(buf));
    done=0;
    ok=DeviceIoControl(vol,IOCTL_STORAGE_GET_DEVICE_NUMBER,NULL,0,buf,sizeof(num)-1,&done,NULL);
    TEST(!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && !done && !memcmp(buf,guard,sizeof(buf)));
    TEST(CloseHandle(vol));
}
int main(void) {
    test_paths();
    test_device();
    test_service();
    printf("VOLUME service arch=%u checks=%d failed=%d\n",(unsigned)sizeof(void*)*8,checks,failed);
    return failed!=0;
}
