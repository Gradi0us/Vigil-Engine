#include <windows.h>
#include <stdio.h>
typedef LONG (NTAPI *Query)(HANDLE,ULONG,void*,ULONG,ULONG*);
int main(void) {
 Query query=(Query)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationThread");
 if(!query) return 1;
 HANDLE t=GetCurrentThread();
 ULONG ids[]={0,1,9,12,16,35}, sizes[]={48,32,8,4,4,4};
 for(int i=0;i<6;i++){
  ULONG caps[]={0,sizes[i]-1,sizes[i],sizes[i]+8};
  for(int j=0;j<4;j++){
   ULONG n=999; ULONGLONG buf[8]={0};
   LONG st=query(t,ids[i],buf,caps[j],&n);
   printf("QA599 id=%lu cap=%lu status=%08lx n=%lu\n",ids[i],caps[j],st,n);
  }
 }
 int prior=GetThreadPriority(t);
 for(int p=-2;p<=2;p++){
  if(!SetThreadPriority(t,p))return 2;
  ULONG n=0,buf[12]={0};LONG st=query(t,0,buf,sizeof buf,&n);
  printf("QA599 prio=%d status=%08lx base=%lu ids=%d\n",p,st,buf[11],buf[4]==GetCurrentProcessId()&&buf[6]==GetCurrentThreadId());
 }
 SetThreadPriority(t,prior);
 return 0;
}
