#include <windows.h>
#include <rpc.h>
#include <stdio.h>
#include <string.h>

static void inspect(int i,const char *tag,RPC_BINDING_HANDLE h) {
 UUID id={0}; RPC_CSTR str=NULL;
 RPC_STATUS x=RpcBindingInqObject(h,&id), y=RpcBindingToStringBindingA(h,&str);
 printf("QA621 %d %s inq=%ld data=%08lx str=%ld %s\n",i,tag,x,id.Data1,y,str?(char*)str:"-");
 if(str)RpcStringFreeA(&str);
}

int main(void) {
 const char *cases[]={"ncalrpc:[VigilTest]","ncalrpc:","ncacn_ip_tcp:127.0.0.1[54321]","abcd1234-abcd-1234-abc1-333333333333@ncalrpc:[VigilTest]"};
 UUID id={0x1234abcd,0xffff,0x5678,{0,1,2,3,4,5,6,7}};
 for(int i=0;i<4;i++){
  RPC_BINDING_HANDLE h=NULL,copy=NULL;
  RPC_STATUS status=RpcBindingFromStringBindingA((RPC_CSTR)cases[i],&h);
  printf("QA621 %d open=%ld\n",i,status);
  if(status)continue;
  inspect(i,"initial",h);
  if(RpcBindingSetObject(h,&id))return 1;
  inspect(i,"changed",h);
  if(RpcBindingCopy(h,&copy))return 2;
  if(RpcBindingSetObject(h,NULL))return 3;
  inspect(i,"cleared",h);
  inspect(i,"copy",copy);
  printf("QA621 %d reset=%ld\n",i,RpcBindingReset(copy));
  inspect(i,"reset",copy);
  RpcBindingFree(&copy);
  RpcBindingFree(&h);
 }
 return 0;
}
