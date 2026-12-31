// Compare fixed-size NT thread queries on Windows and the guest runtime.
// x86_64-w64-mingw32-gcc or i686-w64-mingw32-gcc -O2 client_threadinfo.c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef LONG (NTAPI *Query)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef struct {
    LONG exit_code;
    void *teb;
    HANDLE pid, tid;
    ULONG_PTR affinity;
    LONG priority, base;
} Basic;
static int checks, failures;
static Query query;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL %d: %s\n", __LINE__, #expr); ++failures; } } while(0)
static DWORD WINAPI worker(void *arg) {
    *(void **)arg = NtCurrentTeb();
    return 0x12345678;
}
static void sizes(HANDLE thread, ULONG kind, ULONG size) {
    const ULONG lengths[] = {0, size - 1, size, size + 1, size + 8};
    for (int i = 0; i < 5; ++i) {
        ULONG n = 0x12345678;
        union { ULONGLONG align; BYTE data[80]; } b;
        memset(&b, 0xa5, sizeof(b));
        ULONG len = lengths[i], status = query(thread, kind, b.data, len, &n);
        int ok = len == size, intact = 1;
        for (size_t j = ok ? size : 0; j < sizeof(b); ++j)
            if (b.data[j] != 0xa5) intact = 0;
        printf("size class=%lu length=%lu status=%08lx written=%lu intact=%d\n",kind,len,status,n,intact);
        CHECK(status == (ok ? 0 : 0xc0000004ul));
        // Native NT leaves ReturnLength untouched on a size error.
        // WOW64 marshals basic info and times, even for a short call.
        if (ok || sizeof(void *) == 8 || kind != 9) {
            ULONG expected = 0x12345678;
            if (sizeof(void *) == 4 && kind == 0) expected = size;
            if (sizeof(void *) == 4 && kind == 1) expected = 0;
            CHECK(n == (ok ? size : expected));
        }
        CHECK(intact);
    }
}
static void basic(HANDLE thread, DWORD tid, LONG status, void *teb, int priority) {
    Basic b = {0};
    ULONG n = 0;
    LONG rc = query(thread, 0, &b, sizeof(b), &n);
    printf("basic rc=%08lx n=%lu status=%08lx pid=%d tid=%d teb=%d cpu=%d prio=%ld relative=%ld\n",
           rc,n,b.exit_code,(DWORD_PTR)b.pid == GetCurrentProcessId(),(DWORD_PTR)b.tid == tid,
           b.teb == teb,!!b.affinity,b.priority,b.base);
    CHECK(rc == 0);
    CHECK(n == sizeof(b));
    CHECK(b.exit_code == status);
    CHECK((DWORD_PTR)b.pid == GetCurrentProcessId());
    CHECK((DWORD_PTR)b.tid == tid);
    // A dead thread no longer owns a usable TEB.
    if (status == STILL_ACTIVE) CHECK(b.teb == teb);
    CHECK(b.affinity != 0);
    CHECK(b.base == priority);
}
int main(void) {
    query = (Query)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationThread");
    if (!query) return 2;
    HANDLE self = GetCurrentThread();
    sizes(self,0,sizeof(Basic));
    sizes(self,1,32);
    sizes(self,9,sizeof(void *));
    sizes(self,12,4);
    sizes(self,16,4);
    sizes(self,35,4);
    int saved = GetThreadPriority(self);
    for (int p = -2; p <= 2; ++p) {
        CHECK(SetThreadPriority(self,p));
        basic(self,GetCurrentThreadId(),STILL_ACTIVE,NtCurrentTeb(),p);
    }
    CHECK(SetThreadPriority(self,saved));
    DWORD id = 0;
    // A running thread can receive a transient scheduler boost. Set the
    // priority on a suspended worker, then read it before it can execute.
    DWORD saved_class = GetPriorityClass(GetCurrentProcess());
    const DWORD classes[] = { NORMAL_PRIORITY_CLASS, BELOW_NORMAL_PRIORITY_CLASS,
                              IDLE_PRIORITY_CLASS, ABOVE_NORMAL_PRIORITY_CLASS };
    const int centers[] = {8,6,4,10};
    const int values[] = {THREAD_PRIORITY_IDLE,-2,-1,0,1,2,THREAD_PRIORITY_TIME_CRITICAL};
    void *sample = NULL;
    HANDLE parked = CreateThread(NULL,0,worker,&sample,CREATE_SUSPENDED,&id);
    if (!parked) return 7;
    for (int k=0; k<4; ++k) {
        CHECK(SetPriorityClass(GetCurrentProcess(),classes[k]));
        for (int j=0; j<7; ++j) {
            int delta = values[j];
            CHECK(SetThreadPriority(parked,delta));
            Basic info = {0};
            CHECK(query(parked,0,&info,sizeof(info),NULL) == 0);
            int expected = j == 0 ? 1 : j == 6 ? 15 : centers[k] + delta;
            int relative = j == 0 ? -16 : j == 6 ? 16 : delta;
            if (info.priority != expected || info.base != relative)
                printf("priority class=%lu delta=%d got=%ld,%ld expected=%d,%d\n",
                       classes[k],delta,info.priority,info.base,expected,relative);
            CHECK(info.priority == expected);
            CHECK(info.base == relative);
        }
    }
    CHECK(SetPriorityClass(GetCurrentProcess(),saved_class));
    CHECK(SetThreadPriority(parked,THREAD_PRIORITY_NORMAL));
    CHECK(ResumeThread(parked) == 1);
    if (WaitForSingleObject(parked,5000) != WAIT_OBJECT_0) return 8;
    CHECK(sample != NULL);
    CHECK(CloseHandle(parked));
    void *teb = NULL;
    HANDLE th = CreateThread(NULL,0,worker,&teb,CREATE_SUSPENDED,&id);
    if (!th) return 3;
    void *start = NULL;
    ULONG len = 0;
    LONG rc = query(th,9,&start,sizeof(start),&len);
    printf("start rc=%08lx length=%lu same=%d\n",rc,len,start == (void *)worker);
    CHECK(rc == 0);
    CHECK(len == sizeof(start));
    CHECK(start == (void *)worker);
    Basic live = {0};
    CHECK(query(th,0,&live,sizeof(live),NULL) == 0);
    CHECK(live.exit_code == STILL_ACTIVE);
    CHECK((DWORD_PTR)live.tid == id);
    CHECK((DWORD_PTR)live.pid == GetCurrentProcessId());
    printf("suspended valid=%d different=%d\n",live.teb != NULL,live.teb != NtCurrentTeb());
    CHECK(live.teb != NULL && live.teb != NtCurrentTeb());
    CHECK(ResumeThread(th) == 1);
    if (WaitForSingleObject(th,5000) != WAIT_OBJECT_0) return 4;
    CHECK(teb != NULL);
    CHECK(live.teb == teb);
    basic(th,id,0x12345678,NULL,0);
    CHECK(CloseHandle(th));
    for (int i = 0; i < 24; ++i) {
        void *seen = NULL;
        HANDLE held = CreateThread(NULL,0,worker,&seen,CREATE_SUSPENDED,&id);
        if (!held) return 5;
        Basic before = {0}, again = {0};
        CHECK(query(held,0,&before,sizeof(before),NULL) == 0);
        CHECK(query(held,0,&again,sizeof(again),NULL) == 0);
        CHECK(before.teb && before.teb == again.teb);
        if (before.teb) {
            NT_TIB *tib = before.teb;
            CHECK(tib->Self == tib);
            CHECK((uintptr_t)tib->StackBase > (uintptr_t)tib->StackLimit);
        }
        if (i % 2) CHECK(TerminateThread(held,77));
        else CHECK(ResumeThread(held) == 1);
        if (WaitForSingleObject(held,5000) != WAIT_OBJECT_0) return 6;
        CHECK(i % 2 ? !seen : seen == before.teb);
        DWORD code = 0;
        CHECK(GetExitCodeThread(held,&code) && code == (i % 2 ? 77 : 0x12345678));
        CHECK(CloseHandle(held));
    }
    printf("THREADINFO bits=%u checks=%d failures=%d\n",(unsigned)sizeof(void *)*8,checks,failures);
    return failures != 0;
}
