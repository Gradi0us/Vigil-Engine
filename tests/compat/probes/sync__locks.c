// Khóa trong tiến trình: critical section, SRW, biến điều kiện, WaitOnAddress, InitOnce, rào chắn, SList.
#include "../probe.h"
#pragma comment(lib, "synchronization.lib")

static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static DWORD join(HANDLE h) { DWORD c = 0xDEAD; if (!h) return c; if (WaitForSingleObject(h, 6000) == WAIT_OBJECT_0) GetExitCodeThread(h, &c); CloseHandle(h); return c; }
static DWORD run(LPTHREAD_START_ROUTINE f, void *p) { return join(go(f, p)); }
static void until(volatile LONG *v, LONG want) { for (int i = 0; i < 300 && *v < want; i++) Sleep(10); }

// ---- critical section ----
static void show(const char *k, CRITICAL_SECTION *s) {
    printf("%s : lock %ld, depth %ld, mine %d, debug %s, spin %llx\n", k, s->LockCount, s->RecursionCount, (DWORD)(ULONG_PTR)s->OwningThread == GetCurrentThreadId(),
        (LONG_PTR)s->DebugInfo == -1 ? "-1" : s->DebugInfo ? "set" : "0", (unsigned long long)s->SpinCount);
}
static DWORD WINAPI try_cs(void *p) { BOOL ok = TryEnterCriticalSection((CRITICAL_SECTION *)p); if (ok) LeaveCriticalSection((CRITICAL_SECTION *)p); return ok; }
static volatile LONG cs_in;
static DWORD WINAPI enter_cs(void *p) { EnterCriticalSection((CRITICAL_SECTION *)p); InterlockedIncrement(&cs_in); LeaveCriticalSection((CRITICAL_SECTION *)p); return 0; }
static void critical(void) {
    CRITICAL_SECTION s; HANDLE t[3];
    InitializeCriticalSection(&s); show("Initialize", &s);
    EnterCriticalSection(&s); show("Enter", &s); EnterCriticalSection(&s); show("Enter twice", &s);
    P_NUM("TryEnter by owner", TryEnterCriticalSection(&s)); show("three deep", &s); P_NUM("TryEnter by other", run(try_cs, &s));
    LeaveCriticalSection(&s); LeaveCriticalSection(&s); P_NUM("TryEnter by other, still held", run(try_cs, &s));
    for (int i = 0; i < 3; i++) { char k[40]; t[i] = go(enter_cs, &s); Sleep(150); sprintf(k, "LockCount with %d waiting", i + 1); P_NUM(k, s.LockCount); }
    LeaveCriticalSection(&s); P_NUM("all waiters done", WaitForMultipleObjects(3, t, TRUE, 5000)); for (int i = 0; i < 3; i++) CloseHandle(t[i]);
    P_NUM("entered", cs_in); show("after contention", &s); P_NUM("TryEnter by other, free", run(try_cs, &s));
    DeleteCriticalSection(&s); printf("deleted : lock %ld, depth %ld, debug zero %d\n", s.LockCount, s.RecursionCount, s.DebugInfo == NULL);
    P_VAL("AndSpinCount(4000)", InitializeCriticalSectionAndSpinCount(&s, 4000)); show("spin 4000", &s);
    P_NUM("SetSpinCount(100)", SetCriticalSectionSpinCount(&s, 100)); P_NUM("SetSpinCount(0)", SetCriticalSectionSpinCount(&s, 0)); show("spin 0", &s); DeleteCriticalSection(&s);
    P_VAL("AndSpinCount(0x80000400)", InitializeCriticalSectionAndSpinCount(&s, 0x80000400)); show("spin high bit", &s); DeleteCriticalSection(&s);
    P_VAL("Ex(no debug info)", InitializeCriticalSectionEx(&s, 1000, CRITICAL_SECTION_NO_DEBUG_INFO)); show("no debug info", &s); DeleteCriticalSection(&s);
    P_VAL("Ex(flags 0)", InitializeCriticalSectionEx(&s, 1000, 0)); show("flags 0", &s); DeleteCriticalSection(&s);
    P_VAL("Ex(flags 1)", InitializeCriticalSectionEx(&s, 1000, 1));
    P_VAL("Ex(flags 0x80000000)", InitializeCriticalSectionEx(&s, 1000, 0x80000000));
}

// ---- SRW ----
static SRWLOCK srw = SRWLOCK_INIT; static volatile LONG srw_in, srw_now, srw_peak;
static DWORD WINAPI srw_try(void *p) { (void)p; int r = 0; if (TryAcquireSRWLockShared(&srw)) { r |= 1; ReleaseSRWLockShared(&srw); } if (TryAcquireSRWLockExclusive(&srw)) { r |= 2; ReleaseSRWLockExclusive(&srw); } return r; }
static DWORD WINAPI srw_write(void *p) { (void)p; AcquireSRWLockExclusive(&srw); InterlockedIncrement(&srw_in); Sleep(30); ReleaseSRWLockExclusive(&srw); return 0; }
static DWORD WINAPI srw_read(void *p) { (void)p; AcquireSRWLockShared(&srw); LONG n = InterlockedIncrement(&srw_now); for (LONG o = srw_peak; n > o; o = srw_peak) if (InterlockedCompareExchange(&srw_peak, n, o) == o) break; Sleep(150); InterlockedDecrement(&srw_now); ReleaseSRWLockShared(&srw); return 0; }
static void srw_locks(void) {
    HANDLE t[5];
    P_NUM("value free", (ULONG_PTR)srw.Ptr); P_NUM("other tries, free", run(srw_try, NULL));
    AcquireSRWLockExclusive(&srw); P_NUM("value exclusive", (ULONG_PTR)srw.Ptr); P_NUM("other tries, exclusive", run(srw_try, NULL)); P_NUM("owner tries exclusive", TryAcquireSRWLockExclusive(&srw)); P_NUM("owner tries shared", TryAcquireSRWLockShared(&srw)); ReleaseSRWLockExclusive(&srw);
    AcquireSRWLockShared(&srw); P_NUM("value shared", (ULONG_PTR)srw.Ptr); P_NUM("other tries, shared", run(srw_try, NULL)); P_NUM("shared twice", TryAcquireSRWLockShared(&srw)); P_NUM("value shared by two", (ULONG_PTR)srw.Ptr); ReleaseSRWLockShared(&srw);
    t[0] = go(srw_write, NULL); Sleep(150); P_NUM("writer waits", srw_in); P_NUM("other tries, writer waiting", run(srw_try, NULL)); ReleaseSRWLockShared(&srw); join(t[0]); P_NUM("writer ran", srw_in); P_NUM("value after", (ULONG_PTR)srw.Ptr);
    AcquireSRWLockExclusive(&srw); for (int i = 0; i < 5; i++) t[i] = go(srw_read, NULL); Sleep(100); ReleaseSRWLockExclusive(&srw); P_NUM("readers done", WaitForMultipleObjects(5, t, TRUE, 5000)); P_NUM("readers together", srw_peak); for (int i = 0; i < 5; i++) CloseHandle(t[i]);
    P_NUM("value at end", (ULONG_PTR)srw.Ptr);
}

// ---- biến điều kiện ----
static CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT; static CRITICAL_SECTION cs; static volatile LONG cv_ready, cv_out;
static DWORD WINAPI cv_cs(void *p) { int deep = p != NULL; EnterCriticalSection(&cs); if (deep) EnterCriticalSection(&cs); InterlockedIncrement(&cv_ready); BOOL ok = SleepConditionVariableCS(&cv, &cs, 4000); if (ok) InterlockedIncrement(&cv_out); LONG d = cs.RecursionCount; if (deep) LeaveCriticalSection(&cs); LeaveCriticalSection(&cs); return ok | d << 4; }
static DWORD WINAPI cv_srw(void *p) { ULONG f = p ? CONDITION_VARIABLE_LOCKMODE_SHARED : 0; if (f) AcquireSRWLockShared(&srw); else AcquireSRWLockExclusive(&srw); InterlockedIncrement(&cv_ready); BOOL ok = SleepConditionVariableSRW(&cv, &srw, 4000, f); if (ok) InterlockedIncrement(&cv_out); if (f) ReleaseSRWLockShared(&srw); else ReleaseSRWLockExclusive(&srw); return ok; }
static void conditions(void) {
    HANDLE t[6]; InitializeCriticalSection(&cs);
    EnterCriticalSection(&cs); WakeConditionVariable(&cv); WakeAllConditionVariable(&cv);
    P_VAL("wake is not remembered", SleepConditionVariableCS(&cv, &cs, 20)); P_NUM("lock taken back", cs.RecursionCount); P_VAL("timeout 0", SleepConditionVariableCS(&cv, &cs, 0)); LeaveCriticalSection(&cs);
    P_NUM("variable value", (ULONG_PTR)cv.Ptr);
    AcquireSRWLockExclusive(&srw); P_VAL("SRW timeout", SleepConditionVariableSRW(&cv, &srw, 20, 0)); P_NUM("SRW taken back", run(srw_try, NULL)); ReleaseSRWLockExclusive(&srw);
    AcquireSRWLockShared(&srw); P_VAL("SRW shared timeout", SleepConditionVariableSRW(&cv, &srw, 20, CONDITION_VARIABLE_LOCKMODE_SHARED)); P_NUM("SRW shared taken back", run(srw_try, NULL)); ReleaseSRWLockShared(&srw);
    for (int i = 0; i < 4; i++) t[i] = go(cv_cs, NULL); until(&cv_ready, 4); Sleep(120);
    WakeConditionVariable(&cv); until(&cv_out, 1); Sleep(80); P_NUM("wake one", cv_out); WakeAllConditionVariable(&cv); until(&cv_out, 4); P_NUM("wake all", cv_out);
    P_NUM("wake order done", WaitForMultipleObjects(4, t, TRUE, 5000)); for (int i = 0; i < 4; i++) CloseHandle(t[i]);
    cv_ready = cv_out = 0; for (int i = 0; i < 6; i++) t[i] = go(cv_srw, (void *)(INT_PTR)(i & 1)); until(&cv_ready, 6); Sleep(120);
    AcquireSRWLockExclusive(&srw); WakeAllConditionVariable(&cv); Sleep(60); P_NUM("woken but lock held", cv_out); ReleaseSRWLockExclusive(&srw); until(&cv_out, 6); P_NUM("SRW wake all", cv_out); WaitForMultipleObjects(6, t, TRUE, 5000); for (int i = 0; i < 6; i++) CloseHandle(t[i]);
    // Vào hai lần rồi ngủ: chỉ nhả một lần
    cv_ready = 0; t[0] = go(cv_cs, (void *)1); until(&cv_ready, 1); Sleep(100); P_NUM("nested sleep, other can enter", run(try_cs, &cs)); WakeConditionVariable(&cv); P_NUM("nested sleep result", join(t[0]));
    DeleteCriticalSection(&cs);
}

// ---- WaitOnAddress ----
static volatile LONG64 cell; static volatile LONG woken, sitting; static SIZE_T cell_size = 8;
static DWORD WINAPI on_address(void *p) { LONG64 same = cell; InterlockedIncrement(&sitting); BOOL ok = WaitOnAddress((volatile void *)p, &same, cell_size, 4000); if (ok) InterlockedIncrement(&woken); return ok; }
static void addresses(void) {
    HANDLE t[4]; LONG64 z = 0; char k[64];
    for (SIZE_T n = 0; n <= 16; n++) { if (n == 1 || n == 2 || n == 4 || n == 8) continue; LONG64 a[2] = { 0, 0 }, b[2] = { 0, 0 }; sprintf(k, "bad size %d", (int)n); P_VAL(k, WaitOnAddress(a, b, n, 1)); }
    for (cell_size = 1; cell_size <= 8; cell_size *= 2) {
        woken = sitting = 0; for (int i = 0; i < 4; i++) t[i] = go(on_address, (void *)&cell); until(&sitting, 4); Sleep(120);
        WakeByAddressSingle((void *)&cell); until(&woken, 1); Sleep(60); sprintf(k, "wake single, size %d", (int)cell_size); P_NUM(k, woken);
        WakeByAddressAll((void *)&cell); WaitForMultipleObjects(4, t, TRUE, 5000); sprintf(k, "wake all, size %d", (int)cell_size); P_NUM(k, woken); for (int i = 0; i < 4; i++) CloseHandle(t[i]);
    }
    cell_size = 4; woken = sitting = 0; t[0] = go(on_address, (void *)&cell); until(&sitting, 1); Sleep(80); WakeByAddressAll((char *)&cell + 4); Sleep(80); P_NUM("wake at neighbour address", woken); WakeByAddressSingle((void *)&cell); P_NUM("wake at address", join(t[0]));
    P_VAL("timeout 0, same", WaitOnAddress(&cell, &z, 8, 0)); z = 1; P_VAL("timeout 0, differs", WaitOnAddress(&cell, &z, 8, 0)); z = (LONG64)1 << 40; P_VAL("differs only in high half, size 4", WaitOnAddress(&cell, &z, 4, 5)); P_VAL("differs only in high half, size 8", WaitOnAddress(&cell, &z, 8, 5));
}

// ---- InitOnce ----
static volatile LONG once_runs; static INIT_ONCE once_many = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK once_ok(INIT_ONCE *o, void *arg, void **ctx) { (void)o; Sleep(30); InterlockedIncrement(&once_runs); if (ctx) *ctx = arg; return TRUE; }
static BOOL CALLBACK once_bad(INIT_ONCE *o, void *arg, void **ctx) { (void)o; (void)arg; (void)ctx; InterlockedIncrement(&once_runs); SetLastError(1234); return FALSE; }
static DWORD WINAPI once_thread(void *p) { void *c = NULL; (void)p; return InitOnceExecuteOnce(&once_many, once_ok, (void *)0x40, &c) && c == (void *)0x40; }
static DWORD WINAPI once_mixed(void *p) { BOOL pend = 7; SetLastError(0); return InitOnceBeginInitialize((INIT_ONCE *)p, 0, &pend, NULL) ? 1000 : GetLastError(); }
static void init_once(void) {
    INIT_ONCE o = INIT_ONCE_STATIC_INIT; void *c = (void *)1; BOOL pend = 7; HANDLE t[6]; int good = 0;
    P_VAL("callback fails", InitOnceExecuteOnce(&o, once_bad, NULL, &c)); P_NUM("ran", once_runs); P_VAL("retry succeeds", InitOnceExecuteOnce(&o, once_ok, (void *)0x100, &c)); P_NUM("context", (ULONG_PTR)c); c = NULL; P_VAL("third", InitOnceExecuteOnce(&o, once_ok, (void *)0x200, &c)); P_NUM("context kept", (ULONG_PTR)c); P_NUM("ran total", once_runs);
    c = (void *)1; P_VAL("check done", InitOnceBeginInitialize(&o, INIT_ONCE_CHECK_ONLY, &pend, &c)); P_NUM("pending", pend); P_NUM("context by check", (ULONG_PTR)c);
    once_runs = 0; for (int i = 0; i < 6; i++) t[i] = go(once_thread, NULL); for (int i = 0; i < 6; i++) good += join(t[i]) == 1; P_NUM("6 threads ok", good); P_NUM("6 threads, runs", once_runs);
    InitOnceInitialize(&o); pend = 7; P_VAL("check not started", InitOnceBeginInitialize(&o, INIT_ONCE_CHECK_ONLY, &pend, NULL)); P_NUM("pending not started", pend);
    P_VAL("begin", InitOnceBeginInitialize(&o, 0, &pend, NULL)); P_NUM("pending begin", pend); pend = 7; P_VAL("check started", InitOnceBeginInitialize(&o, INIT_ONCE_CHECK_ONLY, &pend, NULL)); P_NUM("pending started", pend);
    P_VAL("complete failed", InitOnceComplete(&o, INIT_ONCE_INIT_FAILED, NULL)); P_VAL("begin again", InitOnceBeginInitialize(&o, 0, &pend, NULL)); P_NUM("pending again", pend); P_VAL("complete with low bits", InitOnceComplete(&o, 0, (void *)3)); P_VAL("complete", InitOnceComplete(&o, 0, (void *)0x80)); P_VAL("complete twice", InitOnceComplete(&o, 0, (void *)0x80));
    InitOnceInitialize(&o); P_VAL("complete without begin", InitOnceComplete(&o, 0, NULL));
    InitOnceInitialize(&o); pend = 7; P_VAL("async 1", InitOnceBeginInitialize(&o, INIT_ONCE_ASYNC, &pend, NULL)); P_NUM("async 1 pending", pend); pend = 7; P_VAL("async 2", InitOnceBeginInitialize(&o, INIT_ONCE_ASYNC, &pend, NULL)); P_NUM("async 2 pending", pend);
    P_VAL("async complete", InitOnceComplete(&o, INIT_ONCE_ASYNC, (void *)0x20)); P_VAL("async complete loser", InitOnceComplete(&o, INIT_ONCE_ASYNC, (void *)0x40)); c = NULL; P_VAL("async result", InitOnceBeginInitialize(&o, INIT_ONCE_CHECK_ONLY, &pend, &c)); P_NUM("async context", (ULONG_PTR)c);
    InitOnceInitialize(&o); P_VAL("bad flags", InitOnceBeginInitialize(&o, 0x10, &pend, NULL)); InitOnceInitialize(&o); P_VAL("check and async", InitOnceBeginInitialize(&o, INIT_ONCE_CHECK_ONLY | INIT_ONCE_ASYNC, &pend, NULL));
    static INIT_ONCE mixed; InitOnceBeginInitialize(&mixed, INIT_ONCE_ASYNC, &pend, NULL); P_NUM("sync begin on async", run(once_mixed, &mixed)); // có thể kẹt nên chạy ở luồng riêng
}

// ---- rào chắn ----
static SYNCHRONIZATION_BARRIER bar; static volatile LONG leaders, phase_bad, phase_sum; static DWORD bar_flags;
static DWORD WINAPI bar_thread(void *p) { (void)p; for (int i = 1; i <= 200; i++) { InterlockedIncrement(&phase_sum); if (EnterSynchronizationBarrier(&bar, bar_flags)) InterlockedIncrement(&leaders); if (phase_sum < i * 4) InterlockedIncrement(&phase_bad); if (EnterSynchronizationBarrier(&bar, bar_flags)) InterlockedIncrement(&leaders); } return 0; }
static void barriers(void) {
    static const DWORD flags[] = { 0, SYNCHRONIZATION_BARRIER_FLAGS_BLOCK_ONLY, SYNCHRONIZATION_BARRIER_FLAGS_SPIN_ONLY, SYNCHRONIZATION_BARRIER_FLAGS_NO_DELETE }; HANDLE t[4]; char k[64];
    for (int f = 0; f < 4; f++) {
        if (f == 2) { SYSTEM_INFO si; GetSystemInfo(&si); if (si.dwNumberOfProcessors < 4) { P_SKIP("barrier spin only"); continue; } }
        bar_flags = flags[f]; leaders = phase_bad = phase_sum = 0; sprintf(k, "init(%d)", f); P_VAL(k, InitializeSynchronizationBarrier(&bar, 4, -1)); for (int i = 0; i < 4; i++) t[i] = go(bar_thread, NULL);
        sprintf(k, "finished(%d)", f); P_NUM(k, WaitForMultipleObjects(4, t, TRUE, 15000)); sprintf(k, "one leader per phase(%d)", f); P_NUM(k, leaders); sprintf(k, "early passes(%d)", f); P_NUM(k, phase_bad); for (int i = 0; i < 4; i++) CloseHandle(t[i]); sprintf(k, "delete(%d)", f); P_VAL(k, DeleteSynchronizationBarrier(&bar));
    }
    P_VAL("total 1", InitializeSynchronizationBarrier(&bar, 1, 0)); P_VAL("enter alone", EnterSynchronizationBarrier(&bar, 0)); P_VAL("enter alone again", EnterSynchronizationBarrier(&bar, 0)); DeleteSynchronizationBarrier(&bar);
    P_VAL("total 0", InitializeSynchronizationBarrier(&bar, 0, 0)); P_VAL("total -1", InitializeSynchronizationBarrier(&bar, -1, 0)); P_VAL("spin -2", InitializeSynchronizationBarrier(&bar, 1, -2));
}

// ---- SList ----
typedef struct { SLIST_ENTRY e; LONG id; } Item;
static SLIST_HEADER *list; static volatile LONG popped;
static DWORD WINAPI list_thread(void *p) { (void)p; for (int i = 0; i < 20000; i++) { SLIST_ENTRY *e = InterlockedPopEntrySList(list); if (e) InterlockedPushEntrySList(list, e); else InterlockedIncrement(&popped); } return 0; }
static void slists(void) {
    Item *it = (Item *)_aligned_malloc(sizeof(Item) * 8, MEMORY_ALLOCATION_ALIGNMENT); list = (SLIST_HEADER *)_aligned_malloc(sizeof *list, MEMORY_ALLOCATION_ALIGNMENT); HANDLE t[4]; if (!it || !list) return;
    InitializeSListHead(list); P_NUM("depth empty", QueryDepthSList(list)); P_NUM("pop empty", InterlockedPopEntrySList(list) != NULL); P_NUM("flush empty", InterlockedFlushSList(list) != NULL);
    for (int i = 0; i < 8; i++) { char k[40]; it[i].id = i; SLIST_ENTRY *was = InterlockedPushEntrySList(list, &it[i].e); sprintf(k, "push %d returns", i); P_NUM(k, was ? ((Item *)was)->id : -1); }
    P_NUM("depth 8", QueryDepthSList(list)); for (int i = 0; i < 4; i++) t[i] = go(list_thread, NULL); P_NUM("4 threads", WaitForMultipleObjects(4, t, TRUE, 10000)); for (int i = 0; i < 4; i++) CloseHandle(t[i]);
    P_NUM("depth kept", QueryDepthSList(list)); P_NUM("never empty", popped); int n = 0, mask = 0; for (SLIST_ENTRY *e = InterlockedFlushSList(list); e; e = e->Next) { n++; mask |= 1 << ((Item *)e)->id; } P_NUM("flushed", n); P_NUM("each once", mask); P_NUM("depth after flush", QueryDepthSList(list));
    _aligned_free(it); _aligned_free(list);
}
PROBE_MAIN({ "critical", critical }, { "srw_locks", srw_locks }, { "conditions", conditions }, { "addresses", addresses }, { "init_once", init_once }, { "barriers", barriers }, { "slists", slists })
