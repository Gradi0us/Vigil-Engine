#include <windows.h>
#include <stdio.h>
int main(void){
 WCHAR exe[1024],dir[1100],file[1150],dst[1150];
 DWORD len=GetModuleFileNameW(NULL,exe,1024);
 if(!len||len>=1024||!wcsrchr(exe,L'\\'))return 2;
 *wcsrchr(exe,L'\\')=0;
 swprintf_s(dir,1100,L"%ls\\QA623_%lu_%llu",exe,GetCurrentProcessId(),GetTickCount64());
 if(!CreateDirectoryW(dir,NULL)){printf("QA623 mkdir=%lu\n",GetLastError());return 3;}
 swprintf_s(file,1150,L"%ls\\v\u1ec7 t\u00ednh.tmp",dir);
 swprintf_s(dst,1150,L"%ls\\new.tmp",dir);
 HANDLE h=CreateFileW(file,GENERIC_READ|GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
 if(h==INVALID_HANDLE_VALUE){RemoveDirectoryW(dir);return 4;}
 DWORD n;BOOL b=WriteFile(h,"test",4,&n,NULL);
 printf("QA623 write=%d\n",b&&n==4);
 HANDLE other=CreateFileW(file,GENERIC_READ,7,NULL,OPEN_EXISTING,0,NULL);
 DWORD err=GetLastError();
 printf("QA623 lock=%lu\n",other==INVALID_HANDLE_VALUE?err:0);
 if(other!=INVALID_HANDLE_VALUE) CloseHandle(other);
 CloseHandle(h);
 const WCHAR *paths[]={dir,file,dst,L"C:\\Windows",L"C:\\Windows\\System32\\kernel32.dll",L"C:\\QA623_missing\\child"};
 for(int i=0;i<6;i++){
  ULARGE_INTEGER free,total;
  b=GetDiskFreeSpaceExW(paths[i],&free,&total,NULL);
  err=GetLastError();
  printf("QA623 disk%d ok=%d err=%lu valid=%d\n",i,b,b?0:err,b&&total.QuadPart&&free.QuadPart<=total.QuadPart);
 }
 b=MoveFileW(file,dst);printf("QA623 rename=%d\n",b);
 printf("QA623 delete=%d\n",DeleteFileW(b?dst:file));
 printf("QA623 cleanup=%d\n",RemoveDirectoryW(dir));
 return 0;
}
