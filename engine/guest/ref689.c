#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <rpc.h>
#include <rpcdce.h>
#include <rpcdcep.h>
#include <stdio.h>
#include <string.h>

// Enumerate only the ephemeral interface and object UUIDs of this test.
static int scan(RPC_SERVER_INTERFACE *srv,UUID *obj,int minor,int option,const char *endpoint,int wide){
    RPC_IF_ID req={srv->InterfaceId.SyntaxGUID,1,(unsigned short)minor}, found={0};
    RPC_EP_INQ_HANDLE q=NULL;
    int status=RpcMgmtEpEltInqBegin(NULL,obj?RPC_C_EP_MATCH_BY_BOTH:RPC_C_EP_MATCH_BY_IF,&req,option,obj,&q);
    if(status)return -status;
    int n=0;
    for(;;){
        RPC_BINDING_HANDLE b=NULL;
        RPC_CSTR text=NULL,ansi=NULL;
        RPC_WSTR annotation=NULL;
        UUID actual;
        status=wide?RpcMgmtEpEltInqNextW(q,&found,&b,&actual,&annotation):RpcMgmtEpEltInqNextA(q,&found,&b,&actual,&ansi);
        if(status)break;
        int bad=memcmp(&found.Uuid,&req.Uuid,sizeof(UUID))||found.VersMajor!=1||found.VersMinor!=2||
            (obj&&memcmp(obj,&actual,sizeof(UUID)))||RpcBindingToStringBindingA(b,&text)||!strstr((char*)text,endpoint)||
            (wide?(!annotation||wcscmp((wchar_t*)annotation,L"Vigil689")):(!ansi||strcmp((char*)ansi,"Vigil689")));
        if(text)RpcStringFreeA(&text);
        if(ansi)RpcStringFreeA(&ansi);
        if(annotation)RpcStringFreeW(&annotation);
        RpcBindingFree(&b);
        if(bad||++n>2){n=-3;break;}
    }
    if(RpcMgmtEpEltInqDone(&q))return -2;
    return status==RPC_X_NO_MORE_ENTRIES?n:-status;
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
        int all=scan(&srv,NULL,0,RPC_C_VERS_ALL,argv[4],0);
        int low=scan(&srv,&a,1,RPC_C_VERS_COMPATIBLE,argv[4],1);
        int high=scan(&srv,&a,3,RPC_C_VERS_COMPATIBLE,argv[4],0);
        int exact=scan(&srv,&b,2,RPC_C_VERS_EXACT,argv[4],0);
        int otherCount=scan(&srv,&other,2,RPC_C_VERS_EXACT,argv[4],0);
        printf("QA689 all=%d low=%d high=%d exact=%d other=%d\n",all,low,high,exact,otherCount);
        return all!=2||low!=1||high||exact!=1||otherCount;
    }
    if(UuidCreate(&srv.InterfaceId.SyntaxGUID)||UuidCreate(&a)||UuidCreate(&b))return 1;
    struct {unsigned long Count; UUID *Uuid[2];} objs={2,{&a,&b}};
    char endpoint[96];sprintf_s(endpoint,sizeof endpoint,"VigilLocalQA689%lu",GetCurrentProcessId());
    RPC_BINDING_VECTOR *v=NULL;
    RPC_STATUS e=RpcServerUseProtseqEpA((RPC_CSTR)"ncalrpc",8,(RPC_CSTR)endpoint,NULL);
    if(!e)e=RpcServerInqBindings(&v);
    if(!e)e=RpcEpRegisterW(&srv,v,(UUID_VECTOR*)&objs,(RPC_WSTR)L"Vigil689");
    if(e){printf("QA689 setup=%ld\n",e);return 2;}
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
    int removed=scan(&srv,&a,2,RPC_C_VERS_EXACT,endpoint,0),kept=scan(&srv,&b,2,RPC_C_VERS_EXACT,endpoint,1);
    objs.Uuid[0]=&b;
    RPC_STATUS last=RpcEpUnregister(&srv,v,(UUID_VECTOR*)&objs);
    RpcBindingVectorFree(&v);
    printf("QA689 child=%lu unregister=%ld removed=%d kept=%d last=%ld\n",rc,u,removed,kept,last);
    return rc||u||removed||kept!=1||last;
}
