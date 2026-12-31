#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

static LONG fired;
static VOID CALLBACK apc(ULONG_PTR value) { InterlockedAdd(&fired,(LONG)value); }
static DWORD WINAPI send_apc(void *thread) {
    Sleep(25);
    return !QueueUserAPC(apc,(HANDLE)thread,2);
}
#define CHECK(x) do { if (!(x)) {printf("FAIL677 line=%d err=%lu fired=%ld n=%lu\n",__LINE__,GetLastError(),fired,n);return 1;} } while (0)
int main(void) {
    ULONG n=99;
    OVERLAPPED_ENTRY item={0};
    HANDLE port=CreateIoCompletionPort(INVALID_HANDLE_VALUE,NULL,0,1), thread=NULL;
    CHECK(port!=NULL);
    CHECK(QueueUserAPC(apc,GetCurrentThread(),1));
    CHECK(!GetQueuedCompletionStatusEx(port,&item,1,&n,1,FALSE));
    CHECK(GetLastError()==WAIT_TIMEOUT && !fired && !n);
    n=99;
    CHECK(!GetQueuedCompletionStatusEx(port,&item,1,&n,1000,TRUE));
    CHECK(GetLastError()==WAIT_IO_COMPLETION && n==0);
    printf("QA677 immediate=%lu n=%lu fired=%ld\n",GetLastError(),n,fired);
    CHECK(fired==1);
    CHECK(DuplicateHandle(GetCurrentProcess(),GetCurrentThread(),GetCurrentProcess(),&thread,0,FALSE,DUPLICATE_SAME_ACCESS));
    HANDLE sender=CreateThread(NULL,0,send_apc,thread,0,NULL);
    CHECK(sender);
    n=99;
    CHECK(!GetQueuedCompletionStatusEx(port,&item,1,&n,2000,TRUE));
    CHECK(GetLastError()==WAIT_IO_COMPLETION && n==0);
    printf("QA677 delayed=%lu n=%lu fired=%ld\n",GetLastError(),n,fired);
    CHECK(fired==3);
    CHECK(WaitForSingleObject(sender,2000)==WAIT_OBJECT_0);
    CHECK(PostQueuedCompletionStatus(port,12,34,NULL));
    CHECK(GetQueuedCompletionStatusEx(port,&item,1,&n,0,TRUE));
    CHECK(n==1 && item.lpCompletionKey==34 && item.dwNumberOfBytesTransferred==12);
    CHECK(CloseHandle(sender) && CloseHandle(thread) && CloseHandle(port));
    puts("QA677 pass=1");
    return 0;
}
