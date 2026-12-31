#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
static DWORD WINAPI apt(void *arg){
 APTTYPE a=APTTYPE_CURRENT;APTTYPEQUALIFIER q=APTTYPEQUALIFIER_NONE;
 HRESULT hr=CoGetApartmentType(&a,&q);
 printf("QA639 %s hr=%08lx a=%d q=%d\n",(char*)arg,hr,a,q);
 return 0;
}
static void other(char *label){
 HANDLE t=CreateThread(NULL,0,apt,label,0,NULL);
 if(!t||WaitForSingleObject(t,5000))ExitProcess(9);
 CloseHandle(t);
}
int main(void){
 apt("cold");
 CoInitializeEx(NULL,COINIT_MULTITHREADED);apt("mta");other("implicit");
 CoUninitialize();apt("released");
 CoInitialize(NULL);apt("sta");CoUninitialize();
 CO_MTA_USAGE_COOKIE c=NULL,d=NULL;
 if(SUCCEEDED(CoIncrementMTAUsage(&c))&&SUCCEEDED(CoIncrementMTAUsage(&d))){
 printf("QA639 distinct=%d\n",c!=d);apt("cookie");CoDecrementMTAUsage(c);apt("one");CoDecrementMTAUsage(d);apt("none");}
 HANDLE p=CreateIoCompletionPort(INVALID_HANDLE_VALUE,NULL,0,0);
 if(!p)return 1;
 LARGE_INTEGER a,b,f;QueryPerformanceFrequency(&f);
 for(int run=0;run<4;run++){
 QueryPerformanceCounter(&a);
 for(unsigned i=0;i<100000;i+=100){
 for(unsigned j=0;j<100;j++)if(!PostQueuedCompletionStatus(p,i+j,1+i+j,NULL))return 2;
 for(unsigned k=0;k<100;){
 OVERLAPPED_ENTRY items[64];ULONG n=0;
 if(!GetQueuedCompletionStatusEx(p,items,64,&n,1000,FALSE)||!n||n>100-k)return 3;
 for(ULONG j=0;j<n;j++,k++)if(items[j].dwNumberOfBytesTransferred!=i+k||items[j].lpCompletionKey!=1+i+k)return 4;
 }}
 QueryPerformanceCounter(&b);printf("BENCH run=%d us=%lld\n",run,1000000*(b.QuadPart-a.QuadPart)/f.QuadPart);
 }
 CloseHandle(p);puts("QA639 IOCP=400000");return 0;
}
