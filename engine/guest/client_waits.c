// Compare the public registered-wait contract on two local threads.
// Only private, unnamed objects, no process inspection or external services.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { checks++; if (!(x)) { printf("ERR wait line=%d err=%lu\n",__LINE__,GetLastError()); return 1; } } while(0)
static unsigned checks;
enum { WAIT_LIMIT=5000 };
typedef struct {
    HANDLE go, began, release, done, worker, registration;
    LONG calls, timed, errors, early;
    DWORD owner;
} Step;
static DWORD WINAPI run(void *v) {
    Step *s=v;
    return WaitForSingleObject(s->go,WAIT_LIMIT)==WAIT_OBJECT_0 ? 17 : 18;
}
static void CALLBACK notice(void *v,BOOLEAN timed) {
    Step *s=v;
    if (!InterlockedCompareExchangePointer((PVOID volatile *)&s->registration,NULL,NULL))
        InterlockedIncrement(&s->early);
    if (GetCurrentThreadId()==s->owner) InterlockedIncrement(&s->errors);
    if (timed) InterlockedIncrement(&s->timed);
    InterlockedIncrement(&s->calls);
    if (!SetEvent(s->began) || WaitForSingleObject(s->release,WAIT_LIMIT)!=WAIT_OBJECT_0)
        InterlockedIncrement(&s->errors);
}
static int one(int mode) {
    // 0: active thread, 1: already terminated, 2: cancelled while live,
    // 3: finite timeout, 4: async cancellation mid-callback, 5: suspended.
    Step set[2]={0};
    for (int i=0;i<2;i++) {
        Step *s=set+i;
        s->go=CreateEventW(NULL,TRUE,FALSE,NULL);
        s->began=CreateEventW(NULL,TRUE,FALSE,NULL);
        s->release=CreateEventW(NULL,TRUE,mode!=4,NULL);
        s->done=CreateEventW(NULL,TRUE,FALSE,NULL);
        s->owner=GetCurrentThreadId();
        CHECK(s->go && s->began && s->release && s->done);
        s->worker=CreateThread(NULL,0,run,s,mode==5?CREATE_SUSPENDED:0,NULL);
        CHECK(s->worker);
        if(mode==1) CHECK(SetEvent(s->go) && !WaitForSingleObject(s->worker,WAIT_LIMIT));
        CHECK(RegisterWaitForSingleObject(&s->registration,s->worker,notice,s,
                                          mode==3?25:INFINITE,WT_EXECUTEONLYONCE));
        CHECK(s->registration!=NULL);
    }
    for (int i=1;i>=0;i--) {
        Step *s=set+i;
        if(mode!=1 && mode!=3) {
            CHECK(WaitForSingleObject(s->began,0)==WAIT_TIMEOUT && s->calls==0);
            DWORD code=0;
            CHECK(GetExitCodeThread(s->worker,&code) && code==STILL_ACTIVE);
        }
        if(mode==2) CHECK(UnregisterWaitEx(s->registration,INVALID_HANDLE_VALUE));
        if(mode==5) CHECK(ResumeThread(s->worker)==1);
        if(mode!=1 && mode!=3) CHECK(SetEvent(s->go));
        if(mode!=2) {
            CHECK(!WaitForSingleObject(s->began,WAIT_LIMIT));
            if(mode==4) {
                CHECK(!UnregisterWaitEx(s->registration,s->done) && GetLastError()==ERROR_IO_PENDING);
                CHECK(WaitForSingleObject(s->done,0)==WAIT_TIMEOUT);
                CHECK(SetEvent(s->release) && !WaitForSingleObject(s->done,WAIT_LIMIT));
            } else CHECK(UnregisterWaitEx(s->registration,INVALID_HANDLE_VALUE));
        }
        if(mode==3) CHECK(SetEvent(s->go));
        CHECK(!WaitForSingleObject(s->worker,WAIT_LIMIT));
        DWORD code=0;
        CHECK(GetExitCodeThread(s->worker,&code) && code==17);
        if(s->early || s->errors || s->calls!=(mode!=2) || s->timed!=(mode==3))
            printf("QA detail mode=%d early=%ld errors=%ld calls=%ld timed=%ld\n",mode,s->early,s->errors,s->calls,s->timed);
        CHECK(s->calls==(mode!=2) && s->timed==(mode==3) && s->errors==0);
        CloseHandle(s->worker); CloseHandle(s->go); CloseHandle(s->began);
        CloseHandle(s->release); CloseHandle(s->done);
    }
    return 0;
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    for(int mode=0;mode<6;mode++) {
        for(int j=0;j<6;j++) if(one(mode))return 1;
        printf("QA wait mode=%d pairs=6 checks=%u\n",mode,checks);
    }
    printf("QA wait pairs=36 workers=72 checks=%u errors=0\n",checks);
    return 0;
}
