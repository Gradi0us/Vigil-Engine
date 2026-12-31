#define _WIN32_WINNT 0x0a00
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <rpc.h>
#include <stdio.h>
static HANDLE signal;
static DWORD owner;
static OVERLAPPED ov;
static volatile LONG calls;
static DWORD err,transferred,other,same;
static VOID CALLBACK complete(DWORD e,DWORD n,LPOVERLAPPED p){
 err=e;transferred=n;other=GetCurrentThreadId()!=owner;same=p==&ov;
 InterlockedIncrement(&calls);
 SetEvent(signal);
}
int main(void){
 WSADATA w;if(WSAStartup(0x202,&w))return 1;
 RPC_BINDING_HANDLE h=NULL;
 if(RpcBindingFromStringBindingA((RPC_CSTR)"ncalrpc:[VigilTest]",&h))return 2;
 unsigned opts[]={12,13,17,65535};
 for(unsigned i=0;i<sizeof(opts)/sizeof(opts[0]);i++){
  ULONG_PTR value=0;
  RPC_STATUS prev=RpcBindingInqOption(h,opts[i],&value); printf("QA638 opt=%u initial=%ld val=%llu\n",opts[i],prev,prev?0ULL:(unsigned long long)value);
  RPC_STATUS a=RpcBindingSetOption(h,opts[i],1);
  RPC_STATUS b=RpcBindingInqOption(h,opts[i],&value);
  printf("QA638 opt=%u set=%ld query=%ld val=%llu\n",opts[i],a,b,b?0ULL:(unsigned long long)value);
 }
 RpcBindingFree(&h);
 owner=GetCurrentThreadId();
 signal=CreateEventW(NULL,TRUE,FALSE,NULL);
 for(int i=0;i<2;i++){
  ADDRINFOEXW hints={0},*res=NULL;
  hints.ai_family=AF_INET;
  hints.ai_socktype=SOCK_STREAM;
  HANDLE cancel=NULL;
  ZeroMemory(&ov,sizeof(ov));ResetEvent(signal);calls=0;
  int ret=GetAddrInfoExW(L"sg-downloader-api.hoyoverse.com",L"443",NS_DNS,NULL,&hints,&res,NULL,&ov,complete,&cancel);
  if(i&&ret==997&&cancel)GetAddrInfoExCancel(&cancel);
  if(ret==997&&WaitForSingleObject(signal,12000)!=0)return 3;
  printf("QA638 i=%d ret=%d calls=%ld err=%lu bytes=%lu thread=%lu same=%lu status=%d res=%d\n",i,ret,calls,err,transferred,other,same,GetAddrInfoExOverlappedResult(&ov),res!=NULL);
  if(res)FreeAddrInfoExW(res);
 }
 CloseHandle(signal);WSACleanup();return 0;
}

