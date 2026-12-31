// Two independent one-shot registrations on one thread. Verify exit
// visibility (including FLS teardown) and completion events when a callback
// unregisters itself. Never reuse a registration after unregistering it.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
static unsigned checks, errors;
#define NEED(expr) do { checks++; if (!(expr)) { printf("FAIL line=%d err=%lu\n",__LINE__, GetLastError()); ExitProcess(2); } } while (0)
#define EXPECT(expr) do { checks++; if (!(expr)) { errors++; printf("FAIL mode=%u slot=%u line=%d\n",mode,i,__LINE__); } } while (0)
enum { LIMIT = 5000, CODE = 0x34561234 };
typedef struct {
    HANDLE release, worker;
    DWORD key, owner;
    LONG cleanup;
} Target;
typedef struct {
    Target *target;
    HANDLE token, started, finish, done;
    LONG calls;
    DWORD unregisterErr, code, ready;
    BOOL wasTimed, sameThread, earlyDone, cleaned, hasCode, timesOk;
} Ticket;
static void CALLBACK cleanup(void *arg) {
    Target *t=arg;
    if (t) InterlockedIncrement(&t->cleanup);
}
static DWORD WINAPI worker(void *arg) {
    Target *t=arg;
    if (!FlsSetValue(t->key,t)) return 1;
    if (WaitForSingleObject(t->release,LIMIT)!=WAIT_OBJECT_0) return 2;
    ExitThread(CODE);
}
static void CALLBACK fired(void *arg, BOOLEAN timed) {
    Ticket *s=arg;
    Target *t=s->target;
    FILETIME created, ended, kernel, user;
    InterlockedIncrement(&s->calls);
    s->wasTimed=timed;
    s->sameThread=GetCurrentThreadId()==t->owner;
    s->cleaned=InterlockedCompareExchange(&t->cleanup,0,0)==1;
    s->ready=WaitForSingleObject(t->worker,0);
    s->hasCode=GetExitCodeThread(t->worker,&s->code);
    s->timesOk=GetThreadTimes(t->worker,&created,&ended,&kernel,&user) &&
        (ended.dwLowDateTime || ended.dwHighDateTime) && CompareFileTime(&created,&ended)<=0;
    SetLastError(0);
    s->unregisterErr=UnregisterWaitEx(s->token,s->done)?0:GetLastError();
    s->earlyDone=WaitForSingleObject(s->done,0)!=WAIT_TIMEOUT;
    SetEvent(s->started);
    WaitForSingleObject(s->finish,LIMIT);
}
static HANDLE event(void) { return CreateEventW(NULL,TRUE,FALSE,NULL); }
static void cycle(unsigned mode) {
    Target t={0};
    Ticket a[2]={0};
    t.owner=GetCurrentThreadId();
    t.key=FlsAlloc(cleanup);
    NEED(t.key!=FLS_OUT_OF_INDEXES);
    NEED((t.release=event()));
    NEED((t.worker=CreateThread(NULL,0,worker,&t,0,NULL)));
    for (unsigned i=0;i<2;i++) {
        Ticket *s=&a[i];
        s->target=&t;
        s->started=event(); s->finish=event(); s->done=event();
        NEED(s->started && s->finish && s->done);
        NEED(RegisterWaitForSingleObject(&s->token,t.worker,fired,s,INFINITE,WT_EXECUTEONLYONCE));
        NEED(WaitForSingleObject(s->started,0)==WAIT_TIMEOUT);
    }
    NEED(a[0].token!=a[1].token);
    if (mode<2) {
        Ticket *s=&a[mode];
        NEED(UnregisterWaitEx(s->token,s->done));
        NEED(WaitForSingleObject(s->done,LIMIT)==WAIT_OBJECT_0);
    }
    NEED(SetEvent(t.release));
    NEED(WaitForSingleObject(t.worker,LIMIT)==WAIT_OBJECT_0);
    for (unsigned i=0;i<2;i++) {
        Ticket *s=&a[i];
        if (i==mode) {
            EXPECT(WaitForSingleObject(s->started,0)==WAIT_TIMEOUT && !s->calls);
        } else {
            NEED(WaitForSingleObject(s->started,LIMIT)==WAIT_OBJECT_0);
            EXPECT(!s->wasTimed && !s->sameThread);
            EXPECT(s->cleaned);
            EXPECT(s->ready==WAIT_OBJECT_0);
            EXPECT(s->hasCode && s->code==CODE);
            EXPECT(s->timesOk);
            EXPECT(s->unregisterErr==ERROR_IO_PENDING);
            EXPECT(!s->earlyDone && WaitForSingleObject(s->done,0)==WAIT_TIMEOUT);
            NEED(SetEvent(s->finish));
            NEED(WaitForSingleObject(s->done,LIMIT)==WAIT_OBJECT_0);
            EXPECT(s->calls==1);
        }
        NEED(CloseHandle(s->started) && CloseHandle(s->finish) && CloseHandle(s->done));
    }
    NEED(t.cleanup==1 && FlsFree(t.key));
    NEED(CloseHandle(t.worker) && CloseHandle(t.release));
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    for (unsigned mode=0;mode<3;mode++) {
        for (unsigned j=0;j<8;j++) cycle(mode);
        printf("QA gswait mode=%u checks=%u errors=%u\n",mode,checks,errors);
    }
    printf("%s gswait bits=%u cycles=24 checks=%u errors=%u\n",errors?"FAIL":"PASS",(unsigned)(8*sizeof(void*)),checks,errors);
    return errors!=0;
}
