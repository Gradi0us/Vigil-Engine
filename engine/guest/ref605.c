#include <windows.h>
#include <stdio.h>
static void result(const char *name,BOOL ok,DWORD n){
 DWORD e=GetLastError();
 printf("QA605 %s ok=%d err=%lu n=%lu\n",name,!!ok,ok?0:e,n);
}
int main(void){
 HANDLE r,w; DWORD n=777,m=0,ready=0; BOOL ok;char buf[32]={0};
 CONSOLE_SCREEN_BUFFER_INFO info;
 if(!CreatePipe(&r,&w,NULL,0))return 1;
 ok=GetConsoleScreenBufferInfo(w,&info);result("buffer",ok,0);
 ok=GetConsoleMode(r,&m);result("mode",ok,0);
 ok=WriteConsoleA(w,"x",1,&n,NULL);result("writeA",ok,n);
 n=777;ok=WriteConsoleW(w,L"x",1,&n,NULL);result("writeW",ok,n);
 WriteFile(w,"abc",3,&m,NULL);
 n=777;ok=ReadConsoleA(r,buf,1,&n,NULL);result("readA",ok,n);
 WriteFile(w,"abc",3,&m,NULL);
 n=777;ok=ReadConsoleW(r,buf,1,&n,NULL);result("readW",ok,n);
 ok=PeekNamedPipe(r,NULL,0,NULL,&ready,NULL);result("remaining",ok,ready);
 CloseHandle(w);CloseHandle(r);
 SC_HANDLE scm=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
 if(!scm)return 2;
 SC_HANDLE rpc=OpenServiceW(scm,L"RpcSs",SERVICE_QUERY_STATUS);
 result("rpc",rpc!=NULL,0);
 if(rpc)CloseServiceHandle(rpc);
 SC_HANDLE svc=OpenServiceW(scm,L"Winmgmt",SERVICE_QUERY_STATUS);
 result("open",svc!=NULL,0);
 if(svc){
  BYTE data[128]; DWORD caps[]={0,1,35,36,128};
  for(int i=0;i<5;i++){
   n=777;ok=QueryServiceStatusEx(svc,SC_STATUS_PROCESS_INFO,data,caps[i],&n);
   result("status",ok,n);
  }
  CloseServiceHandle(svc);
 }
 CloseServiceHandle(scm);return 0;
}
