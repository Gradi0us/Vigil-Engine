#include <windows.h>
#include <rpc.h>
#include <rpcdce.h>
#include <rpcdcep.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv) {
    RPC_SERVER_INTERFACE srv={0};
    srv.Length=sizeof(srv);
    if(argc==3){
        if(UuidFromStringA((RPC_CSTR)argv[1],&srv.InterfaceId.SyntaxGUID))return 11;
        srv.InterfaceId.SyntaxVersion.MajorVersion=1;
        RPC_BINDING_HANDLE b=NULL;
        RPC_CSTR result=NULL;
        if(RpcBindingFromStringBindingA((RPC_CSTR)"ncalrpc:",&b))return 12;
        RPC_STATUS status=RpcEpResolveBinding(b,&srv);
        int ok=!status&&!RpcBindingToStringBindingA(b,&result)&&strstr((char*)result,argv[2])!=NULL;
        if(result)RpcStringFreeA(&result);
        RpcBindingFree(&b);
        return ok?0:13;
    }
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
    if(e){printf("QA672 setup=%ld\n",e);return 2;}
    RPC_STATUS r=RpcEpResolveBinding(client,&srv);
    int found=!r&&!RpcBindingToStringBindingA(client,&result)&&strstr((char*)result,endpoint)!=NULL;
    if(result)RpcStringFreeA(&result);
    RPC_CSTR id=NULL;
    char exe[MAX_PATH], cmd[1024];
    DWORD rc=99;
    if(GetModuleFileNameA(NULL,exe,MAX_PATH)&&!UuidToStringA(&srv.InterfaceId.SyntaxGUID,&id)){
        sprintf_s(cmd,sizeof cmd,"\"%s\" %s %s",exe,id,endpoint);
        RpcStringFreeA(&id);
        STARTUPINFOA si={sizeof(si)};
        PROCESS_INFORMATION pi={0};
        if(CreateProcessA(exe,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)){
            if(WaitForSingleObject(pi.hProcess,15000)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&rc);
            CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        }
    }
    printf("QA672 child=%lu\n",rc);
    RPC_STATUS u=RpcEpUnregister(&srv,v,NULL);
    RpcBindingReset(client);
    RPC_STATUS miss=RpcEpResolveBinding(client,&srv);
    RpcBindingFree(&client);
    RpcBindingVectorFree(&v);
    printf("QA672 found=%d unregister=%ld missing=%ld\n",found,u,miss);
    return !(rc==0&&found&&u==0&&miss==1753);
}
