#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <rpc.h>
#include <rpcdce.h>
#include <rpcdcep.h>
#include <stdio.h>
#include <string.h>

static int lookup(RPC_SERVER_INTERFACE *srv, UUID *obj, int minor, const char *endpoint) {
    RPC_BINDING_HANDLE b=NULL;
    RPC_CSTR text=NULL;
    srv->InterfaceId.SyntaxVersion.MinorVersion=(unsigned short)minor;
    if(RpcBindingFromStringBindingA((RPC_CSTR)"ncalrpc:",&b))return -1;
    if(RpcBindingSetObject(b,obj))return -2;
    int status=RpcEpResolveBinding(b,srv);
    if(!status&&(RpcBindingToStringBindingA(b,&text)||!strstr((char*)text,endpoint)))status=-3;
    if(text)RpcStringFreeA(&text);
    RpcBindingFree(&b);
    return status;
}
int main(int argc,char **argv) {
    RPC_SERVER_INTERFACE srv={0};
    srv.Length=sizeof(srv);
    srv.InterfaceId.SyntaxVersion.MajorVersion=1;
    srv.InterfaceId.SyntaxVersion.MinorVersion=2;
    srv.TransferSyntax.SyntaxGUID.Data1=0x8a885d04;
    srv.TransferSyntax.SyntaxVersion.MajorVersion=2;
    UUID a,b;
    if(argc==5){
        if(UuidFromStringA((RPC_CSTR)argv[1],&srv.InterfaceId.SyntaxGUID)||
           UuidFromStringA((RPC_CSTR)argv[2],&a)||UuidFromStringA((RPC_CSTR)argv[3],&b))return 11;
        UUID other=a;
        other.Data1^=1;
        int x=lookup(&srv,&a,2,argv[4]),y=lookup(&srv,&b,2,argv[4]);
        int low=lookup(&srv,&a,1,argv[4]),high=lookup(&srv,&a,3,argv[4]);
        int missing=lookup(&srv,&other,2,argv[4]),nil=lookup(&srv,NULL,2,argv[4]);
        printf("QA678 first=%d second=%d low=%d high=%d other=%d nil=%d\n",x,y,low,high,missing,nil);
        return x||y||low||high!=1753||missing!=1753||nil!=1753;
    }
    if(UuidCreate(&srv.InterfaceId.SyntaxGUID)||UuidCreate(&a)||UuidCreate(&b))return 1;
    struct {unsigned long Count; UUID *Uuid[2];} objs={2,{&a,&b}};
    char endpoint[96];sprintf_s(endpoint,sizeof endpoint,"VigilLocalQA678%lu",GetCurrentProcessId());
    RPC_BINDING_VECTOR *v=NULL;
    RPC_STATUS e=RpcServerUseProtseqEpA((RPC_CSTR)"ncalrpc",8,(RPC_CSTR)endpoint,NULL);
    if(!e)e=RpcServerInqBindings(&v);
    if(!e)e=RpcEpRegisterA(&srv,v,(UUID_VECTOR*)&objs,NULL);
    if(e){printf("QA678 setup=%ld\n",e);return 2;}
    RPC_CSTR id=NULL,sa=NULL,sb=NULL;
    char exe[MAX_PATH],cmd[1024];
    DWORD rc=99;
    if(GetModuleFileNameA(NULL,exe,MAX_PATH)&&!UuidToStringA(&srv.InterfaceId.SyntaxGUID,&id)&&
       !UuidToStringA(&a,&sa)&&!UuidToStringA(&b,&sb)){
        sprintf_s(cmd,sizeof cmd,"\"%s\" %s %s %s %s",exe,id,sa,sb,endpoint);
        STARTUPINFOA si={0};
        si.cb=sizeof(si);
        PROCESS_INFORMATION pi={0};
        if(CreateProcessA(exe,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)){
            if(WaitForSingleObject(pi.hProcess,15000)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&rc);
            CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        }
    }
    if(id)RpcStringFreeA(&id);
    if(sa)RpcStringFreeA(&sa);
    if(sb)RpcStringFreeA(&sb);
    objs.Count=1;
    RPC_STATUS u=RpcEpUnregister(&srv,v,(UUID_VECTOR*)&objs);
    int removed=lookup(&srv,&a,2,endpoint),kept=lookup(&srv,&b,2,endpoint);
    objs.Uuid[0]=&b;
    RPC_STATUS last=RpcEpUnregister(&srv,v,(UUID_VECTOR*)&objs);
    RpcBindingVectorFree(&v);
    printf("QA678 child=%lu unregister=%ld removed=%d kept=%d last=%ld\n",rc,u,removed,kept,last);
    return rc||u||removed!=1753||kept||last;
}
