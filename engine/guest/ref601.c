#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
int main(void){
 HANDLE h=CreateFileW(L"\\\\.\\Z:",0,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,0,NULL);
 if(h==INVALID_HANDLE_VALUE){printf("QA601 open %lu\n",GetLastError());return 1;}
 DWORD ids[]={0,1,6,7,8},sizes[]={4,8,12,32,512};
 for(int i=0;i<5;i++)for(int j=0;j<5;j++){
 STORAGE_PROPERTY_QUERY q={0};q.PropertyId=(STORAGE_PROPERTY_ID)ids[i];
 DWORD out[128]={0},n=0;BOOL ok=DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&q,sizeof q,out,sizes[j],&n,NULL);
 printf("QA601 id=%lu cap=%lu err=%lu bytes=%lu size=%lu\n",ids[i],sizes[j],ok?0:GetLastError(),n,out[1]);
 }
 CloseHandle(h);return 0;
}

