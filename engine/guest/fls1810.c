#include <windows.h>
#include <stdio.h>
static DWORD key;
static int calls;
static void probe(const char *phase) {
 SetLastError(0);
 void *v=FlsGetValue(key);
 DWORD ge=GetLastError();
 SetLastError(0);
 BOOL ok=FlsSetValue(key,NULL);
 DWORD se=GetLastError();
 printf("CASE fls.%s %d-%lu-%d-%lu\n",phase,!!v,ge,ok,se);
}
static VOID CALLBACK cleanup(PVOID p){ calls++;probe("closing"); }
int main(void) {
 key=FlsAlloc(cleanup);
 if(key==FLS_OUT_OF_INDEXES||!FlsSetValue(key,(PVOID)1)||!FlsFree(key))return 1;
 probe("released");
 DWORD indexes[]={0,256,1024,4079,4080,FLS_OUT_OF_INDEXES};
 for(unsigned j=0;j<sizeof(indexes)/sizeof(*indexes);j++){
    DWORD i=indexes[j];
    SetLastError(0);
    BOOL ok=FlsSetValue(i,(void*)1);
    DWORD err=GetLastError();
    SetLastError(0);
    void *v=FlsGetValue(i);
    DWORD ge=GetLastError();
    printf("CASE fls.index%u %d-%lu-%d-%lu\n",j,ok,err,!!v,ge);
    if(ok)FlsSetValue(i,NULL);
 }
 return calls==1?0:2;
}
