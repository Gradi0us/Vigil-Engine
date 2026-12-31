#include <windows.h>
#include <stdio.h>
int main(void){
 const char *names[]={"config.ini","GenshinImpact.exe"};
 int errors=0;
 for(int i=0;i<2;i++){
 char path[260];sprintf(path,"C:\\HoYoPlay\\games\\Genshin Impact game\\%s",names[i]);
 WIN32_FILE_ATTRIBUTE_DATA info={0};
 BOOL ok=GetFileAttributesExA(path,GetFileExInfoStandard,&info);
 DWORD ae=ok?0:GetLastError(), n=0;char bytes[16];
 HANDLE h=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
 BOOL read=h!=INVALID_HANDLE_VALUE && ReadFile(h,bytes,sizeof(bytes),&n,NULL);
 DWORD re=read?0:GetLastError();
 printf("OTGQA %s attr_error=%lu size=%lu read_error=%lu bytes=%lu\n",names[i],ae,info.nFileSizeLow,re,n);
 if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);
 errors+=!ok||!read||n!=16;
 }
 return errors;
}
