#include <windows.h>
#include <rpc.h>
#include <rpcdce.h>
#include <rpcdcep.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    RPC_SERVER_INTERFACE srv={0};
    srv.Length=sizeof(srv);
    if(UuidCreate(&srv.InterfaceId.SyntaxGUID)!=RPC_S_OK)return 1;
    srv.InterfaceId.SyntaxVersion.MajorVersion=1;
    srv.TransferSyntax.SyntaxGUID.Data1=0x8a885d04;
    srv.TransferSyntax.SyntaxVersion.MajorVersion=2;
    char endpoint[96];sprintf_s(endpoint,sizeof endpoint,"VigilLocalQA%lu",GetCurrentProcessId());
    RPC_BINDING_VECTOR *v=NULL;
    RPC_BINDING_HANDLE client=NULL;
    RPC_CSTR result=NULL;
    RPC_STATUS e=RpcServerUseProtseqEpA((RPC_CSTR)"ncalrpc",8,(RPC_CSTR)endpoint,NULL);
    if(!e)e=RpcServerInqBindings(&v);
    if(!e)e=RpcBindingFromStringBindingA((RPC_CSTR)"ncalrpc:",&client);
    if(!e)e=RpcEpRegisterA(&srv,v,NULL,NULL);
    if(e){printf("QA666 setup=%ld\n",e);return 2;}
    RPC_STATUS r=RpcEpResolveBinding(client,&srv);
    int found=!r&&!RpcBindingToStringBindingA(client,&result)&&strstr((char*)result,endpoint)!=NULL;
    if(result)RpcStringFreeA(&result);
    RPC_STATUS u=RpcEpUnregister(&srv,v,NULL);
    RpcBindingReset(client);
    RPC_STATUS miss=RpcEpResolveBinding(client,&srv);
    RpcBindingFree(&client);
    RpcBindingVectorFree(&v);
    printf("QA666 found=%d unregister=%ld missing=%ld\n",found,u,miss);
    return !(found&&u==0&&miss==1753);
}
