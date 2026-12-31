#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
enum { THREADS=4, EACH=25000, COUNT=THREADS*EACH };
static HANDLE port;
static unsigned char seen[COUNT];
static DWORD WINAPI producer(void *ptr) {
    unsigned base=(unsigned)(ULONG_PTR)ptr*EACH;
    for(unsigned i=0;i<EACH;i++)
        if(!PostQueuedCompletionStatus(port,base+i,base+i+1,NULL)) return 1;
    return 0;
}
int main(void){
    HANDLE th[THREADS];
    port=CreateIoCompletionPort(INVALID_HANDLE_VALUE,NULL,0,THREADS);
    if(!port)return 1;
    for(unsigned i=0;i<THREADS;i++)
        if(!(th[i]=CreateThread(NULL,0,producer,(void*)(ULONG_PTR)i,0,NULL)))return 2;
    for(unsigned count=0;count<COUNT;){
        OVERLAPPED_ENTRY batch[64];ULONG n=0;
        if(!GetQueuedCompletionStatusEx(port,batch,64,&n,5000,FALSE)||!n)return 3;
        for(ULONG i=0;i<n;i++){
            DWORD id=batch[i].dwNumberOfBytesTransferred;
            if(id>=COUNT||seen[id]++||batch[i].lpCompletionKey!=id+1)return 4;
        }
        count+=n;
    }
    if(WaitForMultipleObjects(THREADS,th,TRUE,5000)!=WAIT_OBJECT_0)return 5;
    for(unsigned i=0;i<THREADS;i++){
        DWORD status=1;
        if(!GetExitCodeThread(th[i],&status)||status)return 6;
        CloseHandle(th[i]);
    }
    DWORD bytes;ULONG_PTR key;OVERLAPPED *ov;
    if(GetQueuedCompletionStatus(port,&bytes,&key,&ov,0)||GetLastError()!=WAIT_TIMEOUT)return 7;
    CloseHandle(port);
    puts("QA641 producers=4 unique=100000 duplicate=0 remaining=0");
    return 0;
}
