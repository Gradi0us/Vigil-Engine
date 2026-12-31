#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static HANDLE parse(const wchar_t *s){return (HANDLE)(ULONG_PTR)_wcstoui64(s,NULL,10);}
int wmain(int argc,wchar_t **argv){
 if(argc==5){
  HANDLE map=parse(argv[1]),event=parse(argv[2]),mutex=parse(argv[3]),ack=parse(argv[4]);
  DWORD mask=0;
  DWORD *p=MapViewOfFile(map,FILE_MAP_READ,0,0,4096);
  if(p && *p==604)mask|=1;
  if(p)UnmapViewOfFile(p);
  p=MapViewOfFile(map,FILE_MAP_WRITE,0,0,4096);
  if(!p&&GetLastError()==ERROR_ACCESS_DENIED)mask|=2;
  if(p)UnmapViewOfFile(p);
  if(WaitForSingleObject(event,0)==WAIT_TIMEOUT)mask|=4;
  if(!SetEvent(event)&&GetLastError()==ERROR_ACCESS_DENIED)mask|=8;
  if(WaitForSingleObject(mutex,1000)==WAIT_OBJECT_0&&ReleaseMutex(mutex))mask|=16;
  if(SetEvent(ack))mask|=32;
  if(CloseHandle(map)&&CloseHandle(event)&&CloseHandle(mutex)&&CloseHandle(ack))mask|=64;
  return (int)mask;
 }
 wchar_t exe[1024],cmd[1300],name[64]; DWORD id=GetCurrentProcessId();
 GetModuleFileNameW(NULL,exe,1024);
 swprintf_s(name,64,L"QA604map%lu",id);
 HANDLE map=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,name);
 DWORD *p=MapViewOfFile(map,FILE_MAP_WRITE,0,0,4096);if(!p)return 1;*p=604;
 HANDLE read=OpenFileMappingW(FILE_MAP_READ,TRUE,name);
 swprintf_s(name,64,L"QA604event%lu",id);
 HANDLE ev=CreateEventW(NULL,TRUE,FALSE,name),sync=OpenEventW(SYNCHRONIZE,TRUE,name);
 SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
 swprintf_s(name,64,L"QA604mutex%lu",id);
 HANDLE mutex=CreateMutexW(&sa,FALSE,name);
 swprintf_s(name,64,L"QA604ack%lu",id);
 HANDLE ack=CreateEventW(&sa,TRUE,FALSE,name);
 swprintf_s(cmd,1300,L"\"%ls\" %llu %llu %llu %llu",exe,(ULONG_PTR)read,(ULONG_PTR)sync,(ULONG_PTR)mutex,(ULONG_PTR)ack);
 STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={0};
 if(!CreateProcessW(exe,cmd,NULL,NULL,TRUE,0,NULL,NULL,&si,&pi)){printf("QA604 spawn_error=%lu\n",GetLastError());return 2;}
 DWORD done=WaitForSingleObject(pi.hProcess,8000),code=0;GetExitCodeProcess(pi.hProcess,&code);
 printf("QA604 done=%lu mask=%lu ack=%lu event=%lu\n",done,code,WaitForSingleObject(ack,0),WaitForSingleObject(ev,0));
 CloseHandle(pi.hThread);CloseHandle(pi.hProcess);UnmapViewOfFile(p);CloseHandle(read);CloseHandle(map);CloseHandle(ev);CloseHandle(sync);CloseHandle(mutex);CloseHandle(ack);
 return code==127?0:3;
}
