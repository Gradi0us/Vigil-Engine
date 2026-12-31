#include <windows.h>
#include <winhttp.h>
#include <stdio.h>

static void inspect(HINTERNET h, const char *label){
    DWORD keys[]={2,3,5,6,7};
    for(int i=0;i<5;i++){
        DWORD n=4,v=999; BOOL ok=WinHttpQueryOption(h,keys[i],&v,&n);
        DWORD e=ok?0:GetLastError();
        printf("QA622 %s key=%lu ok=%d ms=%lu err=%lu\n",label,keys[i],ok,v,e);
    }
}
int main(void){
    HINTERNET s=WinHttpOpen(L"VigilQA",WINHTTP_ACCESS_TYPE_NO_PROXY,0,0,0);
    if(!s)return 1;
    inspect(s,"default");
    WinHttpSetTimeouts(s,100,200,300,400);
    HINTERNET c=WinHttpConnect(s,L"localhost",80,0);
    if(!c)return 2;
    inspect(c,"connect");
    BOOL ok=WinHttpSetTimeouts(c,500,600,700,800);
    DWORD e=ok?0:GetLastError();
    printf("QA622 connset ok=%d err=%lu\n",ok,e);
    HINTERNET r=WinHttpOpenRequest(c,L"GET",L"/",0,0,0,0);
    if(!r)return 3;
    inspect(r,"request");
    DWORD data[2]={3000,0};
    DWORD sizes[]={0,1,3,4,5,8};
    for(int j=0;j<6;j++){
        ok=WinHttpSetOption(r,WINHTTP_OPTION_SEND_TIMEOUT,data,sizes[j]);
        e=ok?0:GetLastError();
        printf("QA622 set bytes=%lu ok=%d err=%lu\n",sizes[j],ok,e);
    }
    ok=WinHttpSetTimeouts(r,-1,-1,0,0);
    e=ok?0:GetLastError();
    printf("QA622 special ok=%d err=%lu\n",ok,e);
    inspect(r,"special");
    WinHttpCloseHandle(r);WinHttpCloseHandle(c);WinHttpCloseHandle(s);
    return 0;
}
