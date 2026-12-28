#include <windows.h>
#include <stdio.h>
int main(void){
 char name[96];sprintf(name,"\\\\.\\pipe\\vigil1814-%lu",GetCurrentProcessId());
 HANDLE s=CreateNamedPipeA(name,PIPE_ACCESS_DUPLEX|FILE_FLAG_OVERLAPPED,0,1,4096,4096,0,NULL);
 HANDLE c=CreateFileA(name,GENERIC_WRITE|GENERIC_READ,0,NULL,OPEN_EXISTING,0,NULL);
 if(s==INVALID_HANDLE_VALUE||c==INVALID_HANDLE_VALUE)return 1;
 OVERLAPPED con={0},ov={0},*p=NULL;
 if(!ConnectNamedPipe(s,&con)&&GetLastError()!=ERROR_PIPE_CONNECTED)return 2;
 HANDLE port=CreateIoCompletionPort(s,NULL,123,0);if(!port)return 3;
 CloseHandle(c);
 DWORD n=0; ULONG_PTR key=0;
 BOOL ok=WriteFile(s,"a",1,&n,&ov);DWORD err=ok?0:GetLastError();
 printf("CASE pipe.write %d-%lu\n",ok,err);
 printf("CASE pipe.internal %llu\n",(unsigned long long)ov.Internal); ok=GetQueuedCompletionStatus(port,&n,&key,&p,100);err=ok?0:GetLastError();
 printf("CASE pipe.packet %d-%lu-%d\n",ok,err,p!=NULL);
 CloseHandle(s);CloseHandle(port);return 0;
}

