#include <windows.h>
#include <rpc.h>
#include <stdio.h>

static void inspect(int i, const char *tag, RPC_BINDING_HANDLE h, RPC_STATUS change) {
    unsigned int timeout = 99;
    ULONG_PTR limit = 99;
    RPC_STATUS query = RpcMgmtInqComTimeout(h, &timeout);
    RPC_STATUS option = RpcBindingInqOption(h, RPC_C_OPT_CALL_TIMEOUT, &limit);
    printf("QA627 %d %s set=%ld query=%ld timeout=%u option=%ld limit=%llu\n",
           i, tag, change, query, timeout, option, (unsigned long long)limit);
}

int main(void) {
    const char *cases[] = {"ncalrpc:[VigilTest]", "ncacn_ip_tcp:127.0.0.1[54321]"};
    for (int i=0; i<2; ++i) {
        RPC_BINDING_HANDLE h=NULL, copy=NULL;
        if (RpcBindingFromStringBindingA((RPC_CSTR)cases[i], &h)) return 1;
        inspect(i, "start", h, 0);
        inspect(i, "zero", h, RpcMgmtSetComTimeout(h, 0));
        inspect(i, "max", h, RpcMgmtSetComTimeout(h, 10));
        inspect(i, "bad", h, RpcMgmtSetComTimeout(h, 11));
        inspect(i, "limit", h, RpcBindingSetOption(h, RPC_C_OPT_CALL_TIMEOUT, 4321));
        if (RpcBindingCopy(h, &copy)) return 2;
        inspect(i, "change", h, RpcMgmtSetComTimeout(h, 2));
        inspect(i, "clear", h, RpcBindingSetOption(h, RPC_C_OPT_CALL_TIMEOUT, 0));
        inspect(i, "copy", copy, 0);
        inspect(i, "reset", copy, RpcBindingReset(copy));
        RpcBindingFree(&copy);
        RpcBindingFree(&h);
    }
    return 0;
}
