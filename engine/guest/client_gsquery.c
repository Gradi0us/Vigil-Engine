// Compare the calling process and its own short-lived worker on Windows and Vigil.
// Compile with i686-w64-mingw32-gcc or x86_64-w64-mingw32-gcc -O2 client_gsquery.c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LONG (NTAPI *Query)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef struct {
    LONG status;
    void *peb;
    ULONG_PTR mask;
    LONG priority;
    ULONG_PTR pid, ppid;
} Basic;
typedef struct { ULONG_PTR size; Basic info; ULONG flags; } Extended;
typedef struct {
    LONG status;
    void *teb;
    ULONG_PTR pid, tid, mask;
    LONG priority, delta;
} ThreadInfo;
typedef union { Basic b; Extended x; ThreadInfo t; BYTE bytes[96]; } Buffer;

static Query process, thread;
static unsigned checks, failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { printf("FAIL line=%d %s\n",__LINE__,#expr); ++failures; } } while(0)

static void intact(const Buffer *b, ULONG written) {
    ULONG i = written;
    while (i < sizeof(b->bytes) && b->bytes[i] == 0xa5) ++i;
    CHECK(i == sizeof(b->bytes));
}

static void check_process(LONG priority) {
    ULONG lengths[] = { 0, sizeof(Basic)-1, sizeof(Basic), sizeof(Basic)+1,
                       sizeof(Extended)-1, sizeof(Extended), sizeof(Extended)+1, 48, 64 };
    for (unsigned i=0; i<sizeof(lengths)/sizeof(lengths[0]); ++i) {
        Buffer buf;
        memset(&buf,0xa5,sizeof buf);
        ULONG cap=lengths[i], n=0x12345678;
        ULONG status=process(GetCurrentProcess(),0,&buf,cap,&n);
        if (cap != sizeof(Basic) && cap != sizeof(Extended)) {
            CHECK(status==0xc0000004UL);
            CHECK(n==0x12345678);
            intact(&buf,0);
            continue;
        }
        CHECK(status==0);
        CHECK(n==cap);
        intact(&buf,cap);
        if (status) continue;
        const Basic *b=&buf.b;
        if (cap==sizeof(Extended)) {
            CHECK(buf.x.size==sizeof(Extended));
            CHECK((buf.x.flags & 2) == (sizeof(void*)==4 ? 2UL : 0UL));
            b=&buf.x.info;
        }
        printf("proc cap=%lu status=%08lx mask=%d prio=%ld pid=%d ppid=%d peb=%d\n",
               cap,b->status,!!b->mask,b->priority,b->pid==GetCurrentProcessId(),!!b->ppid,
               b->peb==((void **)NtCurrentTeb())[12]);
        CHECK(b->status==STILL_ACTIVE);
        CHECK(b->peb!=NULL && b->peb==((void **)NtCurrentTeb())[12]);
        CHECK(b->mask!=0);
        // WOW64 preserves the caller's BasePriority bytes. Native x64 sets them.
        CHECK(b->priority==(sizeof(void*)==4 ? (LONG)0xa5a5a5a5UL : priority));
        CHECK(b->pid==GetCurrentProcessId());
    }
}

static void check_thread(HANDLE h, DWORD tid, DWORD code) {
    Buffer buf;
    ULONG n=0x12345678;
    memset(&buf,0xa5,sizeof buf);
    ULONG status=thread(h,0,&buf,sizeof(ThreadInfo)-1,&n);
    CHECK(status==0xc0000004UL);
    CHECK(n==(sizeof(void*)==4 ? sizeof(ThreadInfo) : 0x12345678));
    intact(&buf,0);
    CHECK(thread(h,0,&buf,sizeof(ThreadInfo),&n)==0);
    CHECK(n==sizeof(ThreadInfo));
    intact(&buf,sizeof(ThreadInfo));
    CHECK(buf.t.pid==GetCurrentProcessId());
    CHECK(buf.t.tid==tid);
    CHECK((DWORD)buf.t.status==code);
    if (code==STILL_ACTIVE) CHECK(buf.t.teb!=NULL);
}

static DWORD WINAPI worker(void *ignored) {
    (void)ignored;
    check_thread(GetCurrentThread(),GetCurrentThreadId(),STILL_ACTIVE);
    check_process(8);
    return 23;
}
int main(void) {
    HMODULE dll=GetModuleHandleW(L"ntdll.dll");
    process=(Query)(void *)GetProcAddress(dll,"NtQueryInformationProcess");
    thread=(Query)(void *)GetProcAddress(dll,"NtQueryInformationThread");
    if (!process || !thread) return 2;
    DWORD saved=GetPriorityClass(GetCurrentProcess());
    DWORD classes[]={ABOVE_NORMAL_PRIORITY_CLASS,BELOW_NORMAL_PRIORITY_CLASS,IDLE_PRIORITY_CLASS,NORMAL_PRIORITY_CLASS};
    LONG bases[]={10,6,4,8};
    for (unsigned i=0;i<4;i++) {
        CHECK(SetPriorityClass(GetCurrentProcess(),classes[i]));
        check_process(bases[i]);
    }
    check_thread(GetCurrentThread(),GetCurrentThreadId(),STILL_ACTIVE);
    DWORD tid=0;
    HANDLE h=CreateThread(NULL,0,worker,NULL,CREATE_SUSPENDED,&tid);
    if (!h) return 3;
    check_thread(h,tid,STILL_ACTIVE);
    if (ResumeThread(h)!=1 || WaitForSingleObject(h,5000)!=WAIT_OBJECT_0) return 4;
    check_thread(h,tid,23);
    CHECK(CloseHandle(h));
    CHECK(SetPriorityClass(GetCurrentProcess(),saved));
    printf("GSQUERY bits=%u checks=%u failures=%u\n",(unsigned)sizeof(void*)*8,checks,failures);
    return failures!=0;
}
