// Bể luồng: hàm cũ (QueueUserWorkItem, RegisterWait, BindIoCompletionCallback) và hàm mới (TP_WORK, TP_TIMER, TP_WAIT, TP_IO, nhóm dọn).
#include "../probe.h"

static void until(volatile LONG *v, LONG want) { for (int i = 0; i < 400 && *v < want; i++) Sleep(10); }
static void raise_to(volatile LONG *top, LONG n) { for (LONG o = *top; n > o; o = *top) if (InterlockedCompareExchange(top, n, o) == o) break; }
static volatile LONG runs, now_in, peak, bad, order, last_thread, last_result, last_prio, cancelled, cancel_sum; static HANDLE gate; static void *last_work, *last_ctx;
static void reset(void) { runs = now_in = peak = bad = order = last_result = cancelled = cancel_sum = 0; last_work = last_ctx = NULL; }

// ---- hàm cũ ----
static DWORD WINAPI item(void *p) { last_ctx = p; last_thread = GetCurrentThreadId(); last_prio = GetThreadPriority(GetCurrentThread()); InterlockedIncrement(&runs); return 7; }
static DWORD WINAPI blocker(void *p) { (void)p; LONG n = InterlockedIncrement(&now_in); raise_to(&peak, n); WaitForSingleObject(gate, 5000); InterlockedDecrement(&now_in); InterlockedIncrement(&runs); return 0; }
static void old_items(void) {
    static const ULONG fl[] = { WT_EXECUTEDEFAULT, WT_EXECUTEINIOTHREAD, WT_EXECUTEINPERSISTENTTHREAD, WT_EXECUTELONGFUNCTION, WT_TRANSFER_IMPERSONATION, 0x40 }; char k[64];
    for (int i = 0; i < 6; i++) { reset(); sprintf(k, "queue flags %lx", fl[i]); BOOL ok; P_VAL(k, ok = QueueUserWorkItem(item, (void *)5, fl[i])); if (ok) until(&runs, 1); sprintf(k, "ran flags %lx", fl[i]); P_NUM(k, runs); }
    P_NUM("other thread", last_thread != (LONG)GetCurrentThreadId()); P_NUM("priority", last_prio);
    reset(); for (int i = 0; i < 1000; i++) QueueUserWorkItem(item, NULL, 0); until(&runs, 1000); P_NUM("1000 items", runs);
    gate = CreateEventW(NULL, TRUE, FALSE, NULL); reset(); for (int i = 0; i < 12; i++) QueueUserWorkItem(blocker, NULL, WT_EXECUTELONGFUNCTION); until(&peak, 12); P_NUM("12 long items block together", peak); SetEvent(gate); until(&runs, 12); P_NUM("12 finished", runs); CloseHandle(gate);
}
static void CALLBACK reg_cb(void *p, BOOLEAN timed) { last_ctx = p; last_result = timed; last_thread = GetCurrentThreadId(); InterlockedIncrement(&runs); }
static void CALLBACK reg_slow(void *p, BOOLEAN timed) { (void)p; (void)timed; Sleep(200); InterlockedIncrement(&runs); }
static void registered(void) {
    HANDLE e = CreateEventW(NULL, FALSE, FALSE, NULL), m = CreateEventW(NULL, TRUE, FALSE, NULL), w = NULL;
    reset(); P_VAL("register", RegisterWaitForSingleObject(&w, e, reg_cb, (void *)3, INFINITE, WT_EXECUTEDEFAULT)); Sleep(50); P_NUM("before signal", runs); for (int i = 1; i <= 3; i++) { SetEvent(e); until(&runs, i); } P_NUM("3 signals", runs); P_NUM("timed flag", last_result); P_NUM("context", (LONG_PTR)last_ctx); P_VAL("unregister", UnregisterWaitEx(w, INVALID_HANDLE_VALUE)); SetEvent(e); Sleep(60); P_NUM("after unregister", runs); P_VAL("signal not taken", WaitForSingleObject(e, 0));
    reset(); P_VAL("only once, timeout", RegisterWaitForSingleObject(&w, m, reg_cb, NULL, 30, WT_EXECUTEONLYONCE)); until(&runs, 1); Sleep(80); P_NUM("ran once", runs); P_NUM("timed flag on timeout", last_result); P_VAL("unregister once", UnregisterWaitEx(w, INVALID_HANDLE_VALUE)); reset(); RegisterWaitForSingleObject(&w, m, reg_cb, NULL, 20, 0); until(&runs, 3); P_NUM("repeats on timeout", runs >= 3); UnregisterWaitEx(w, INVALID_HANDLE_VALUE);
    reset(); SetEvent(m); P_VAL("already signalled, once", RegisterWaitForSingleObject(&w, m, reg_cb, NULL, INFINITE, WT_EXECUTEONLYONCE)); until(&runs, 1); Sleep(50); P_NUM("ran for signalled", runs); UnregisterWaitEx(w, INVALID_HANDLE_VALUE); reset(); P_VAL("in wait thread", RegisterWaitForSingleObject(&w, e, reg_cb, NULL, INFINITE, WT_EXECUTEINWAITTHREAD)); SetEvent(e); until(&runs, 1); P_NUM("in wait thread ran", runs); UnregisterWaitEx(w, INVALID_HANDLE_VALUE);
    reset(); RegisterWaitForSingleObject(&w, m, reg_slow, NULL, INFINITE, WT_EXECUTEONLYONCE); Sleep(60); P_VAL("unregister while running", UnregisterWait(w)); P_NUM("did not wait", runs); Sleep(300); reset(); RegisterWaitForSingleObject(&w, m, reg_slow, NULL, INFINITE, WT_EXECUTEONLYONCE); Sleep(60); P_VAL("unregister and wait", UnregisterWaitEx(w, INVALID_HANDLE_VALUE)); P_NUM("waited", runs);
    reset(); ResetEvent(e); RegisterWaitForSingleObject(&w, m, reg_slow, NULL, INFINITE, WT_EXECUTEONLYONCE); Sleep(60); P_VAL("unregister with event", UnregisterWaitEx(w, e)); P_VAL("event fires after callback", WaitForSingleObject(e, 2000)); P_NUM("callback done", runs);
    P_VAL("unregister NULL", UnregisterWait(NULL)); w = NULL; P_VAL("register NULL handle", RegisterWaitForSingleObject(&w, NULL, reg_cb, NULL, INFINITE, WT_EXECUTEONLYONCE)); CloseHandle(e); CloseHandle(m);
}
static volatile LONG io_err, io_bytes; static OVERLAPPED *io_ov;
static void CALLBACK bound(DWORD e, DWORD n, OVERLAPPED *o) { io_err = e; io_bytes = n; io_ov = o; InterlockedIncrement(&runs); }
static HANDLE temp(const wchar_t *name) { return CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL); }
static void bind_io(void) {
    HANDLE f = temp(L"vigil_probe_bind.tmp"); OVERLAPPED o; char b[32]; memset(b, 'x', sizeof b); if (f == INVALID_HANDLE_VALUE) { P_SKIP("bind file"); return; } reset(); P_VAL("BindIoCompletionCallback", BindIoCompletionCallback(f, bound, 0)); P_VAL("bind twice", BindIoCompletionCallback(f, bound, 0));
    memset(&o, 0, sizeof o); BOOL ok = WriteFile(f, b, 32, NULL, &o); P_NUM("write accepted", ok || GetLastError() == ERROR_IO_PENDING); until(&runs, 1); printf("bound callback = %ld, err %ld, bytes %ld, same %d\n", runs, io_err, io_bytes, io_ov == &o); memset(&o, 0, sizeof o); o.Offset = 20; ReadFile(f, b, 32, NULL, &o); until(&runs, 2); printf("bound read = %ld, err %ld, bytes %ld\n", runs, io_err, io_bytes); CloseHandle(f); P_VAL("bind bad handle", BindIoCompletionCallback(INVALID_HANDLE_VALUE, bound, 0));
}

// ---- TP_WORK ----
static void CALLBACK work_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_WORK w) { if (!i) bad++; last_ctx = c; last_work = w; LONG n = InterlockedIncrement(&now_in); raise_to(&peak, n); Sleep(1); InterlockedDecrement(&now_in); InterlockedIncrement(&runs); }
static void CALLBACK gate_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_WORK w) { (void)i; (void)c; (void)w; LONG n = InterlockedIncrement(&now_in); raise_to(&peak, n); WaitForSingleObject(gate, 5000); InterlockedDecrement(&now_in); InterlockedIncrement(&runs); }
static void CALLBACK hold_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_WORK w) { (void)i; (void)c; (void)w; InterlockedIncrement(&now_in); Sleep(250); InterlockedIncrement(&runs); }
static void CALLBACK order_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_WORK w) { (void)i; (void)w; order = order * 10 + (LONG)(LONG_PTR)c; InterlockedIncrement(&runs); }
static void CALLBACK simple_cb(PTP_CALLBACK_INSTANCE i, void *c) { if (!i) bad++; last_ctx = c; InterlockedIncrement(&runs); }
static void CALLBACK cancel_cb(void *obj, void *clean) { InterlockedIncrement(&cancelled); InterlockedExchangeAdd(&cancel_sum, (LONG)(LONG_PTR)obj * 100 + (LONG)(LONG_PTR)clean); }
static void works(void) {
    PTP_WORK w; reset(); P_OK("CreateThreadpoolWork", w = CreateThreadpoolWork(work_cb, (void *)8, NULL)); for (int i = 0; i < 100; i++) SubmitThreadpoolWork(w); WaitForThreadpoolWorkCallbacks(w, FALSE); P_NUM("100 submits", runs); P_NUM("context", (LONG_PTR)last_ctx); P_NUM("same work", last_work == (void *)w); P_NUM("instance missing", bad); P_NUM("ran in parallel", peak > 1); CloseThreadpoolWork(w);
    reset(); w = CreateThreadpoolWork(work_cb, NULL, NULL); SubmitThreadpoolWork(w); CloseThreadpoolWork(w); until(&runs, 1); P_NUM("close right after submit", runs); reset(); P_VAL("TrySubmitThreadpoolCallback", TrySubmitThreadpoolCallback(simple_cb, (void *)6, NULL)); until(&runs, 1); P_NUM("simple ran", runs); P_NUM("simple context", (LONG_PTR)last_ctx);
    // Bể riêng một luồng: việc xếp hàng, hủy việc chưa chạy, thứ tự ưu tiên
    PTP_POOL pool = CreateThreadpool(NULL); TP_CALLBACK_ENVIRON env; P_NUM("CreateThreadpool", pool != NULL); if (!pool) return; SetThreadpoolThreadMaximum(pool, 1); P_VAL("minimum 1", SetThreadpoolThreadMinimum(pool, 1)); InitializeThreadpoolEnvironment(&env); SetThreadpoolCallbackPool(&env, pool);
    reset(); w = CreateThreadpoolWork(work_cb, NULL, &env); for (int i = 0; i < 20; i++) SubmitThreadpoolWork(w); WaitForThreadpoolWorkCallbacks(w, FALSE); P_NUM("single thread pool peak", peak); P_NUM("single thread pool runs", runs); CloseThreadpoolWork(w);
    reset(); PTP_WORK g = CreateThreadpoolWork(hold_cb, NULL, &env); for (int i = 0; i < 10; i++) SubmitThreadpoolWork(g); until(&now_in, 1); WaitForThreadpoolWorkCallbacks(g, TRUE); P_NUM("cancelled queue, only the running one", runs); Sleep(100); P_NUM("nothing starts later", now_in);
    static const TP_CALLBACK_PRIORITY pr[] = { TP_CALLBACK_PRIORITY_LOW, TP_CALLBACK_PRIORITY_NORMAL, TP_CALLBACK_PRIORITY_HIGH }; PTP_WORK q[3]; reset(); SubmitThreadpoolWork(g); until(&now_in, 1);
    for (int i = 0; i < 3; i++) { TP_CALLBACK_ENVIRON e2 = env; SetThreadpoolCallbackPriority(&e2, pr[i]); q[i] = CreateThreadpoolWork(order_cb, (void *)(LONG_PTR)(i + 1), &e2); SubmitThreadpoolWork(q[i]); }
    until(&runs, 4); P_NUM("order for low, normal, high", order); for (int i = 0; i < 3; i++) CloseThreadpoolWork(q[i]); CloseThreadpoolWork(g);
    SetThreadpoolThreadMaximum(pool, 6); P_VAL("minimum 6", SetThreadpoolThreadMinimum(pool, 6)); gate = CreateEventW(NULL, TRUE, FALSE, NULL); reset(); g = CreateThreadpoolWork(gate_cb, NULL, &env); for (int i = 0; i < 9; i++) SubmitThreadpoolWork(g); until(&now_in, 6); Sleep(100); P_NUM("6 threads block together", peak); SetEvent(gate); WaitForThreadpoolWorkCallbacks(g, FALSE); P_NUM("9 ran", runs); CloseThreadpoolWork(g); CloseHandle(gate); DestroyThreadpoolEnvironment(&env); CloseThreadpool(pool);
}
static void groups(void) {
    PTP_POOL pool = CreateThreadpool(NULL); PTP_CLEANUP_GROUP cg = CreateThreadpoolCleanupGroup(); TP_CALLBACK_ENVIRON env; P_NUM("group", cg != NULL); if (!pool || !cg) return;
    SetThreadpoolThreadMaximum(pool, 1); SetThreadpoolThreadMinimum(pool, 1); InitializeThreadpoolEnvironment(&env); SetThreadpoolCallbackPool(&env, pool); SetThreadpoolCallbackCleanupGroup(&env, cg, cancel_cb);
    reset(); PTP_WORK a = CreateThreadpoolWork(work_cb, (void *)1, &env), b = CreateThreadpoolWork(work_cb, (void *)2, &env); for (int i = 0; i < 5; i++) { SubmitThreadpoolWork(a); SubmitThreadpoolWork(b); }
    TrySubmitThreadpoolCallback(simple_cb, (void *)4, &env); // khối này không có đối tượng riêng nhưng vẫn thuộc nhóm
    CloseThreadpoolCleanupGroupMembers(cg, FALSE, NULL); P_NUM("close waits for all", runs); P_NUM("no cancel callbacks", cancelled);
    reset(); a = CreateThreadpoolWork(work_cb, (void *)1, &env); CloseThreadpoolCleanupGroupMembers(cg, TRUE, (void *)50); P_NUM("idle member: callbacks", runs); P_NUM("idle member: cancelled", cancelled); P_NUM("idle member: cancel arguments", cancel_sum);
    reset(); a = CreateThreadpoolWork(work_cb, (void *)1, &env); SubmitThreadpoolWork(a); CloseThreadpoolWork(a); CloseThreadpoolCleanupGroupMembers(cg, FALSE, NULL); P_NUM("member closed by hand still ran", runs); P_NUM("empty group", (CloseThreadpoolCleanupGroupMembers(cg, FALSE, NULL), 1));
    CloseThreadpoolCleanupGroup(cg); DestroyThreadpoolEnvironment(&env); CloseThreadpool(pool);
}
// Hủy cả nhóm khi còn việc xếp hàng: callback hủy phải được gọi với ngữ cảnh của đối tượng
static void group_cancel(void) {
    PTP_POOL pool = CreateThreadpool(NULL); PTP_CLEANUP_GROUP cg = CreateThreadpoolCleanupGroup(); TP_CALLBACK_ENVIRON env; if (!pool || !cg) return; SetThreadpoolThreadMaximum(pool, 1); SetThreadpoolThreadMinimum(pool, 1); InitializeThreadpoolEnvironment(&env); SetThreadpoolCallbackPool(&env, pool); SetThreadpoolCallbackCleanupGroup(&env, cg, cancel_cb);
    reset(); PTP_WORK g = CreateThreadpoolWork(hold_cb, (void *)3, &env), a = CreateThreadpoolWork(work_cb, (void *)1, &env), b = CreateThreadpoolWork(work_cb, (void *)2, &env), idle = CreateThreadpoolWork(work_cb, (void *)9, &env); (void)idle; SubmitThreadpoolWork(g); until(&now_in, 1); for (int i = 0; i < 4; i++) SubmitThreadpoolWork(a); SubmitThreadpoolWork(b); TrySubmitThreadpoolCallback(simple_cb, (void *)4, &env);
    CloseThreadpoolCleanupGroupMembers(cg, TRUE, (void *)50); P_NUM("only running one finished", runs); P_NUM("cancel callbacks", cancelled); P_NUM("cancel callback arguments", cancel_sum); CloseThreadpoolCleanupGroup(cg); DestroyThreadpoolEnvironment(&env); CloseThreadpool(pool); P_NUM("closed", 1);
}

// ---- TP_TIMER, TP_WAIT, TP_IO ----
static FILETIME in_ms(int ms) { ULARGE_INTEGER u; FILETIME f; u.QuadPart = (ULONGLONG)(-(LONGLONG)ms * 10000); f.dwLowDateTime = u.LowPart; f.dwHighDateTime = u.HighPart; return f; }
static void CALLBACK timer_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_TIMER t) { if (!i) bad++; last_ctx = c; last_work = t; InterlockedIncrement(&runs); }
static void pool_timers(void) {
    PTP_TIMER t; FILETIME d = in_ms(20); reset(); P_OK("CreateThreadpoolTimer", t = CreateThreadpoolTimer(timer_cb, (void *)4, NULL)); if (!t) return; P_NUM("set at first", IsThreadpoolTimerSet(t)); SetThreadpoolTimer(t, &d, 0, 0); P_NUM("is set", IsThreadpoolTimerSet(t)); until(&runs, 1); Sleep(60); P_NUM("fired once", runs); P_NUM("context", (LONG_PTR)last_ctx); P_NUM("same timer", last_work == (void *)t); P_NUM("still set after firing", IsThreadpoolTimerSet(t));
    reset(); SetThreadpoolTimer(t, &d, 10, 0); until(&runs, 5); P_NUM("periodic", runs >= 5); SetThreadpoolTimer(t, NULL, 0, 0); P_NUM("set after stop", IsThreadpoolTimerSet(t)); WaitForThreadpoolTimerCallbacks(t, TRUE); LONG was = runs; Sleep(80); P_NUM("stopped", runs - was); d = in_ms(0); reset(); SetThreadpoolTimer(t, &d, 0, 0); until(&runs, 1); P_NUM("due 0", runs); d = in_ms(2000); P_NUM("Ex over idle", SetThreadpoolTimerEx(t, &d, 0, 0)); P_NUM("Ex over pending", SetThreadpoolTimerEx(t, &d, 0, 100)); P_NUM("Ex cancel pending", SetThreadpoolTimerEx(t, NULL, 0, 0)); P_NUM("Ex cancel idle", SetThreadpoolTimerEx(t, NULL, 0, 0));
    reset(); d.dwLowDateTime = 1; d.dwHighDateTime = 0; SetThreadpoolTimer(t, &d, 0, 0); until(&runs, 1); P_NUM("absolute past", runs); CloseThreadpoolTimer(t);
}
static void CALLBACK wait_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_WAIT w, TP_WAIT_RESULT r) { if (!i) bad++; last_ctx = c; last_work = w; last_result = (LONG)r; InterlockedIncrement(&runs); }
static void pool_waits(void) {
    HANDLE e = CreateEventW(NULL, FALSE, FALSE, NULL), s = CreateSemaphoreW(NULL, 0, 5, NULL); PTP_WAIT w; FILETIME d = in_ms(30); reset(); P_OK("CreateThreadpoolWait", w = CreateThreadpoolWait(wait_cb, (void *)2, NULL)); if (!w) return; SetThreadpoolWait(w, e, NULL); Sleep(40); P_NUM("before signal", runs); SetEvent(e); until(&runs, 1); P_NUM("signalled", runs); P_NUM("result signalled", last_result); SetEvent(e); Sleep(80); P_NUM("one shot", runs); P_VAL("second signal left", WaitForSingleObject(e, 0));
    reset(); SetThreadpoolWait(w, e, &d); until(&runs, 1); P_NUM("timed out", runs); P_NUM("result timed out", last_result); d = in_ms(0); reset(); SetThreadpoolWait(w, e, &d); until(&runs, 1); P_NUM("timeout 0 result", last_result); reset(); SetEvent(e); SetThreadpoolWait(w, e, &d); until(&runs, 1); P_NUM("timeout 0, signalled, result", last_result); reset(); SetThreadpoolWait(w, e, NULL); P_NUM("Ex replaces pending", SetThreadpoolWaitEx(w, s, NULL, NULL)); SetEvent(e); Sleep(50); P_NUM("old handle ignored", runs); ReleaseSemaphore(s, 2, NULL); until(&runs, 1); P_NUM("new handle works", runs); P_VAL("one count taken", WaitForSingleObject(s, 0)); P_VAL("no more", WaitForSingleObject(s, 0)); P_NUM("Ex on idle", SetThreadpoolWaitEx(w, NULL, NULL, NULL)); SetThreadpoolWait(w, s, NULL); P_NUM("Ex cancels", SetThreadpoolWaitEx(w, NULL, NULL, NULL)); WaitForThreadpoolWaitCallbacks(w, TRUE); CloseThreadpoolWait(w); CloseHandle(e); CloseHandle(s);
    // 100 lượt chờ cùng lúc, nhiều hơn 64 của WaitForMultipleObjects
    static PTP_WAIT many[100]; HANDLE all = CreateEventW(NULL, TRUE, FALSE, NULL); reset(); for (int i = 0; i < 100; i++) { many[i] = CreateThreadpoolWait(wait_cb, NULL, NULL); SetThreadpoolWait(many[i], all, NULL); } SetEvent(all); until(&runs, 100); P_NUM("100 waits at once", runs); for (int i = 0; i < 100; i++) CloseThreadpoolWait(many[i]); CloseHandle(all);
}
static void CALLBACK io_cb(PTP_CALLBACK_INSTANCE i, void *c, void *o, ULONG e, ULONG_PTR n, PTP_IO io) { if (!i) bad++; last_ctx = c; last_work = io; io_err = (LONG)e; io_bytes = (LONG)n; io_ov = (OVERLAPPED *)o; InterlockedIncrement(&runs); }
static void pool_io(void) {
    HANDLE f = temp(L"vigil_probe_tpio.tmp"); PTP_IO io; OVERLAPPED o; char b[100]; memset(b, 'y', sizeof b); if (f == INVALID_HANDLE_VALUE) { P_SKIP("pool io file"); return; } reset(); P_OK("CreateThreadpoolIo", io = CreateThreadpoolIo(f, io_cb, (void *)12, NULL)); if (!io) { CloseHandle(f); return; }
    memset(&o, 0, sizeof o); StartThreadpoolIo(io); BOOL ok = WriteFile(f, b, 100, NULL, &o); P_NUM("write accepted", ok || GetLastError() == ERROR_IO_PENDING); WaitForThreadpoolIoCallbacks(io, FALSE); printf("io callback = %ld, err %ld, bytes %ld, ov %d, ctx %d, io %d\n", runs, io_err, io_bytes, io_ov == &o, last_ctx == (void *)12, last_work == (void *)io); memset(&o, 0, sizeof o); o.Offset = 60; StartThreadpoolIo(io); ReadFile(f, b, 100, NULL, &o); WaitForThreadpoolIoCallbacks(io, FALSE); printf("io read = %ld, err %ld, bytes %ld\n", runs, io_err, io_bytes);
    memset(&o, 0, sizeof o); o.Offset = 5000; StartThreadpoolIo(io); ok = ReadFile(f, b, 100, NULL, &o); DWORD e = GetLastError(); P_NUM("read past end", ok); P_NUM("read past end error", ok ? 0 : e); if (!ok && e != ERROR_IO_PENDING) CancelThreadpoolIo(io); WaitForThreadpoolIoCallbacks(io, FALSE); P_NUM("callbacks in the end", runs); P_OK("second pool io on file", CreateThreadpoolIo(f, io_cb, NULL, NULL)); CloseHandle(f); CloseThreadpoolIo(io);
}

// ---- việc làm khi callback trả về ----
static HANDLE ret_e, ret_s, ret_m; static CRITICAL_SECTION ret_cs; static volatile LONG long_ok, self_wait;
static void CALLBACK returns_cb(PTP_CALLBACK_INSTANCE i, void *c, PTP_WORK w) {
    (void)w; switch ((int)(LONG_PTR)c) {
    case 0: SetEventWhenCallbackReturns(i, ret_e); break;
    case 1: ReleaseSemaphoreWhenCallbackReturns(i, ret_s, 3); break;
    case 2: WaitForSingleObject(ret_m, 1000); ReleaseMutexWhenCallbackReturns(i, ret_m); break;
    case 3: EnterCriticalSection(&ret_cs); LeaveCriticalSectionWhenCallbackReturns(i, &ret_cs); break;
    case 4: long_ok = CallbackMayRunLong(i); break;
    case 5: DisassociateCurrentThreadFromCallback(i); WaitForThreadpoolWorkCallbacks(w, FALSE); self_wait = 1; break;
    }
    Sleep(60); InterlockedIncrement(&runs);
}
static void on_return(void) {
    PTP_WORK w[6]; int n = 0; ret_e = CreateEventW(NULL, FALSE, FALSE, NULL); ret_s = CreateSemaphoreW(NULL, 0, 10, NULL); ret_m = CreateMutexW(NULL, FALSE, NULL); InitializeCriticalSection(&ret_cs); reset(); for (int i = 0; i < 6; i++) w[i] = CreateThreadpoolWork(returns_cb, (void *)(LONG_PTR)i, NULL);
    SubmitThreadpoolWork(w[0]); P_NUM("event", WaitForSingleObject(ret_e, 3000)); P_NUM("event after body", runs); SubmitThreadpoolWork(w[1]); P_NUM("semaphore", WaitForSingleObject(ret_s, 3000)); while (n < 9 && WaitForSingleObject(ret_s, 0) == 0) n++; P_NUM("semaphore rest", n); SubmitThreadpoolWork(w[2]); WaitForThreadpoolWorkCallbacks(w[2], FALSE); P_NUM("mutex free, not abandoned", WaitForSingleObject(ret_m, 2000)); ReleaseMutex(ret_m);
    SubmitThreadpoolWork(w[3]); WaitForThreadpoolWorkCallbacks(w[3], FALSE); P_NUM("critical section free", TryEnterCriticalSection(&ret_cs)); LeaveCriticalSection(&ret_cs); SubmitThreadpoolWork(w[4]); WaitForThreadpoolWorkCallbacks(w[4], FALSE); P_NUM("CallbackMayRunLong", long_ok); SubmitThreadpoolWork(w[5]); until(&self_wait, 1); P_NUM("wait for self after disassociate", self_wait); until(&runs, 6); P_NUM("all ran", runs); for (int i = 0; i < 6; i++) CloseThreadpoolWork(w[i]);
}
static void stack_info(void) { PTP_POOL p = CreateThreadpool(NULL); TP_POOL_STACK_INFORMATION s; if (!p) return; memset(&s, 0, sizeof s); P_VAL("query stack", QueryThreadpoolStackInformation(p, &s)); s.StackReserve = 0x200000; s.StackCommit = 0x10000; P_VAL("set stack", SetThreadpoolStackInformation(p, &s)); memset(&s, 0, sizeof s); QueryThreadpoolStackInformation(p, &s); printf("stack now = %llx %llx\n", (unsigned long long)s.StackReserve, (unsigned long long)s.StackCommit); CloseThreadpool(p); }
PROBE_MAIN({ "old_items", old_items }, { "registered", registered }, { "bind_io", bind_io }, { "works", works }, { "groups", groups }, { "group_cancel", group_cancel }, { "pool_timers", pool_timers }, { "pool_waits", pool_waits }, { "pool_io", pool_io }, { "on_return", on_return }, { "stack_info", stack_info })
