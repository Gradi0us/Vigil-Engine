#include <windows.h>
#include <stdio.h>
typedef LONG (WINAPI *Query)(HANDLE,ULONG,PVOID,ULONG,PULONG);
int main(void){
 Query q=(Query)GetProcAddress(GetModuleHandleA("ntdll.dll"),"NtQueryObject");
 if(!q)return 1;
 char path[80];sprintf(path,"probe1815-%lu.tmp",GetCurrentProcessId());
 HANDLE f=CreateFileA(path,GENERIC_WRITE,7,NULL,CREATE_NEW,0,NULL);
 if(f==INVALID_HANDLE_VALUE)return 2;
 CloseHandle(f);
 DWORD masks[]={0,GENERIC_READ,GENERIC_WRITE,GENERIC_READ|GENERIC_WRITE,FILE_READ_DATA,FILE_READ_ATTRIBUTES,GENERIC_EXECUTE};
 for(int i=0;i<7;i++){
 f=CreateFileA(path,masks[i],7,NULL,OPEN_EXISTING,0,NULL);
 if(f==INVALID_HANDLE_VALUE)return 3;
 ULONG info[14]={0},len=0;
 LONG status=q(f,0,info,sizeof info,&len);
 printf("CASE rights.%d %lx-%lx-%lu\n",i,status,info[1],len);
 CloseHandle(f);
 }
 DeleteFileA(path);return 0;
}
