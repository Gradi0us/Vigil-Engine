#include <windows.h>
#include <cstdio>
struct WaitCase {HANDLE enter,release; LONG calls,timeout;};
static VOID CALLBACK fire(PVOID context,BOOLEAN timed) {
 auto *w=(WaitCase*)context;
 InterlockedIncrement(&w->calls);
 if(timed)InterlockedIncrement(&w->timeout);
 SetEvent(w->enter); WaitForSingleObject(w->release,2000);
}
static DWORD WINAPI worker(void *gate){
 return WaitForSingleObject((HANDLE)gate,3000)==WAIT_OBJECT_0?42:1;
}
int main(){
 setvbuf(stdout,NULL,_IONBF,0);
 for(int i=0;i<5;++i){
 WaitCase w={CreateEventW(NULL,FALSE,FALSE,NULL),CreateEventW(NULL,TRUE,FALSE,NULL)};
 HANDLE trigger=CreateEventW(NULL,FALSE,FALSE,NULL),done=CreateEventW(NULL,TRUE,FALSE,NULL),h=NULL;
 if(!RegisterWaitForSingleObject(&h,trigger,fire,&w,i==1?30:INFINITE,i==3?0:WT_EXECUTEONLYONCE))return 2;
 if(i!=2){
 if(i!=1)SetEvent(trigger);
 if(WaitForSingleObject(w.enter,3000))return 3;
 }
 if(i==3){
 SetEvent(trigger);
 printf("QA593 overlap %lu\n",WaitForSingleObject(w.enter,400));
 }
 if(i==4)SetEvent(w.release);
 BOOL ok=UnregisterWaitEx(h,i==4?INVALID_HANDLE_VALUE:done);
 DWORD err=ok?0:GetLastError();
 DWORD early=WaitForSingleObject(done,0);
 SetEvent(w.release);
 DWORD end=i==4?0:WaitForSingleObject(done,3000);
 printf("QA593 case%d ok=%d error=%lu early=%lu end=%lu calls=%ld timeout=%ld\n",i,ok,err,early,end,w.calls,w.timeout);
 if(end)return 4;
 CloseHandle(trigger);CloseHandle(done);CloseHandle(w.enter);CloseHandle(w.release);
 }
 for(int i=0;i<2;i++){
  WaitCase w={CreateEventW(NULL,FALSE,FALSE,NULL),CreateEventW(NULL,TRUE,TRUE,NULL)};
  HANDLE gate=CreateEventW(NULL,TRUE,FALSE,NULL),thread=CreateThread(NULL,0,worker,gate,0,NULL),h=NULL;
  if(!thread)return 5;
  if(i){SetEvent(gate);if(WaitForSingleObject(thread,3000))return 6;}
  if(!RegisterWaitForSingleObject(&h,thread,fire,&w,INFINITE,WT_EXECUTEONLYONCE))return 7;
  if(!i)SetEvent(gate);
  DWORD fired=WaitForSingleObject(w.enter,3000);
  if(!UnregisterWaitEx(h,INVALID_HANDLE_VALUE))return 8;
  if(WaitForSingleObject(thread,3000))return 9;
  DWORD code=0;GetExitCodeThread(thread,&code);
  printf("QA593 thread%d fired=%lu calls=%ld timeout=%ld code=%lu\n",i,fired,w.calls,w.timeout,code);
  CloseHandle(thread);CloseHandle(gate);CloseHandle(w.enter);CloseHandle(w.release);
  if(fired||w.calls!=1||w.timeout||code!=42)return 10;
 }
 HANDLE h=NULL;
 SetLastError(12345);
 BOOL ok=RegisterWaitForSingleObject(&h,NULL,fire,NULL,INFINITE,WT_EXECUTEONLYONCE);
 printf("QA593 null_wait ok=%d err=%lu\n",ok,ok?0:GetLastError());
 if(ok)UnregisterWaitEx(h,INVALID_HANDLE_VALUE);
 return 0;
}
