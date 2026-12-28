#include <windows.h>
#include <stdio.h>
static DWORD k;
static volatile LONG calls,seen,ok;
static VOID CALLBACK cleanup(void *v){
 InterlockedIncrement(&calls);
 if(FlsGetValue(k)==v)InterlockedIncrement(&seen);
 if(FlsSetValue(k,NULL))InterlockedIncrement(&ok);
}
static DWORD WINAPI worker(void *p){return !FlsSetValue(k,p);}
int main(void){
 k=FlsAlloc(cleanup);
 if(k==FLS_OUT_OF_INDEXES)return 1;
 HANDLE h[16];
 for(int i=0;i<16;i++)if(!(h[i]=CreateThread(NULL,0,worker,(void*)(SIZE_T)(i+1),0,NULL)))return 2;
 for(int i=0;i<16;i++){if(WaitForSingleObject(h[i],10000)!=WAIT_OBJECT_0)return 3;CloseHandle(h[i]);}
 printf("CASE fls.exit %ld-%ld-%ld\n",calls,seen,ok);
 SetLastError(987);
 BOOL r=FlsSetValue(k,(void*)1);
 DWORD e=GetLastError();
 printf("CASE fls.set %d-%lu\n",r,e);
 SetLastError(987);
 r=FlsFree(k);
 e=GetLastError();
 printf("CASE fls.free %d-%lu-%ld-%ld-%ld\n",r,e,calls,seen,ok);
 return 0;
}
