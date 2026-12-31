#include <windows.h>
#include <stdio.h>
static void check(const char *label,HANDLE h) {
 DWORD flags=0,err=h?0:GetLastError();
 if(h)GetHandleInformation(h,&flags);
 printf("QA603 %s open=%d err=%lu inherit=%lu\n",label,h!=NULL,err,flags&1);
}
static void view(const char *label,HANDLE h,DWORD mode) {
 void *p=MapViewOfFile(h,mode,0,0,4096);
 DWORD e=p?0:GetLastError();
 printf("QA603 %s view=%d err=%lu\n",label,p!=NULL,e);
 if(p)UnmapViewOfFile(p);
}
int main(void){
 WCHAR m[64],e[64],u[64];
 DWORD pid=GetCurrentProcessId();
 swprintf_s(m,64,L"VigilQA603Map%lu",pid);
 swprintf_s(e,64,L"VigilQA603Event%lu",pid);
 swprintf_s(u,64,L"VigilQA603Mutex%lu",pid);
 HANDLE a=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,m);
 HANDLE b=CreateEventW(NULL,TRUE,FALSE,e),c=CreateMutexW(NULL,FALSE,u);
 if(!a||!b||!c)return 1;
 HANDLE x=OpenFileMappingW(FILE_MAP_READ,TRUE,m);
 HANDLE y=OpenEventW(SYNCHRONIZE,TRUE,e),z=OpenMutexW(SYNCHRONIZE,TRUE,u);
 check("map",x);check("event",y);check("mutex",z);
 HANDLE ev=OpenEventW(SYNCHRONIZE,FALSE,e),mu=OpenMutexW(SYNCHRONIZE,FALSE,u);
 check("privateEvent",ev);check("privateMutex",mu);
 if(ev)CloseHandle(ev);if(mu)CloseHandle(mu);
 DWORD modes[]={FILE_MAP_COPY,FILE_MAP_WRITE,GENERIC_READ,GENERIC_WRITE,0};
 for(int i=0;i<5;i++){
  HANDLE h=OpenFileMappingW(modes[i],FALSE,m);
  char label[24];sprintf_s(label,sizeof label,"mode%d",i);check(label,h);
  if(h){
   sprintf_s(label,sizeof label,"read%d",i);view(label,h,FILE_MAP_READ);
   sprintf_s(label,sizeof label,"write%d",i);view(label,h,FILE_MAP_WRITE);
   CloseHandle(h);
  }
 }
 CloseHandle(a);CloseHandle(b);CloseHandle(c);
 view("read",x,FILE_MAP_READ);view("deny",x,FILE_MAP_WRITE);
 DWORD r=SetEvent(y);DWORD err=GetLastError();printf("QA603 set %lu %lu\n",r,r?0:err);
 r=ReleaseMutex(z);err=GetLastError();printf("QA603 release %lu %lu\n",r,r?0:err);
 CloseHandle(x);CloseHandle(y);CloseHandle(z);
 check("goneMap",OpenFileMappingW(FILE_MAP_READ,FALSE,m));
 check("goneEvent",OpenEventW(SYNCHRONIZE,FALSE,e));
 check("goneMutex",OpenMutexW(SYNCHRONIZE,FALSE,u));
 a=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READONLY,0,4096,m);
 x=OpenFileMappingW(FILE_MAP_WRITE,FALSE,m);check("readonly",x);if(x)CloseHandle(x);
 x=OpenFileMappingW(FILE_MAP_COPY,FALSE,m);check("copy",x);if(x){view("copy",x,FILE_MAP_COPY);CloseHandle(x);}
 if(a)CloseHandle(a);return 0;
}
