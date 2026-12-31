// APC, timer chờ được, hàng timer cũ, timer đa phương tiện.
#include "../probe.h"
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif
static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static DWORD join(HANDLE h) { DWORD c = 0xDEAD; if (!h) return c; if (WaitForSingleObject(h, 6000) == WAIT_OBJECT_0) GetExitCodeThread(h, &c); CloseHandle(h); return c; }
static double now(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000 / f.QuadPart; }
static void until(volatile LONG *v, LONG want) { for (int i = 0; i < 300 && *v < want; i++) Sleep(10); }

// ---- APC ----
static volatile LONG n_apc, order, stop, ticks; static HANDLE never;
static void NTAPI apc(ULONG_PTR p) { InterlockedIncrement(&n_apc); order = order * 10 + (LONG)p; }
static void NTAPI apc_nested(ULONG_PTR p) { InterlockedIncrement(&n_apc); if (p) QueueUserAPC(apc_nested, GetCurrentThread(), p - 1); }
static void NTAPI apc_waits(ULONG_PTR p) { order = order * 10 + (LONG)p; if (p == 1) order = order * 10 + (SleepEx(0, TRUE) == WAIT_IO_COMPLETION ? 8 : 9); }
static DWORD WINAPI first_apc(void *p) { (void)p; order = order * 10 + 5; return SleepEx(0, TRUE); }
static DWORD WINAPI alertable(void *p) {
    switch ((int)(INT_PTR)p) {
    case 0: return SleepEx(4000, TRUE);
    case 1: return WaitForSingleObjectEx(never, 4000, TRUE);
    case 2: { HANDLE h[2]; h[0] = never; h[1] = CreateEventW(NULL, TRUE, FALSE, NULL); return WaitForMultipleObjectsEx(2, h, FALSE, 4000, TRUE); }
    case 3: return MsgWaitForMultipleObjectsEx(0, NULL, 4000, QS_ALLINPUT, MWMO_ALERTABLE);
    case 4: { HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1); OVERLAPPED_ENTRY e; ULONG n = 9; SetLastError(0); BOOL ok = GetQueuedCompletionStatusEx(port, &e, 1, &n, 4000, TRUE); DWORD r = ok ? 1000 : GetLastError(); CloseHandle(port); return r; }
    case 5: return SleepEx(1200, FALSE);
    }
    return 0;
}
static DWORD WINAPI busy(void *p) { (void)p; for (double t = now(); !stop && now() - t < 4000;) ticks++; return 3; }
static void apcs(void) {
    HANDLE me = GetCurrentThread(), h; char k[64]; never = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (int i = 1; i <= 4; i++) QueueUserAPC(apc, me, i); Sleep(5); P_NUM("not alertable: ran", n_apc); P_VAL("SleepEx(0) runs them", SleepEx(0, TRUE)); P_NUM("ran", n_apc); P_NUM("order", order); P_VAL("nothing left", SleepEx(0, TRUE));
    n_apc = 0; QueueUserAPC(apc_nested, me, 3); SleepEx(0, TRUE); P_NUM("queued from inside, one wait", n_apc); SleepEx(0, TRUE); P_NUM("queued from inside, two waits", n_apc);
    order = 0; QueueUserAPC(apc_waits, me, 1); QueueUserAPC(apc_waits, me, 2); SleepEx(0, TRUE); P_NUM("alertable wait inside apc", order);
    SetEvent(never); n_apc = 0; QueueUserAPC(apc, me, 1); P_VAL("signalled object and pending apc", WaitForSingleObjectEx(never, 0, TRUE)); P_NUM("apc ran with signalled object", n_apc); SleepEx(0, TRUE); P_NUM("apc ran in the end", n_apc); ResetEvent(never);
    QueueUserAPC(apc, me, 1); P_VAL("timeout 0 and pending apc", WaitForSingleObjectEx(never, 0, TRUE)); while (SleepEx(0, TRUE)) ;
    order = 0; h = CreateThread(NULL, 0, first_apc, NULL, CREATE_SUSPENDED, NULL); P_VAL("queue to thread not started", QueueUserAPC(apc, h, 1)); ResumeThread(h); P_NUM("later alertable wait", join(h)); P_NUM("apc before start routine", order);
    for (int i = 0; i < 6; i++) { n_apc = 0; h = go(alertable, (void *)(INT_PTR)i); Sleep(120); sprintf(k, "queue to waiter %d", i); P_VAL(k, QueueUserAPC(apc, h, 1)); sprintf(k, "waiter %d result", i); P_NUM(k, join(h)); sprintf(k, "waiter %d apc ran", i); P_NUM(k, n_apc); }
    h = go(first_apc, NULL); WaitForSingleObject(h, 3000); P_VAL("queue to finished thread", QueueUserAPC(apc, h, 1)); CloseHandle(h); P_VAL("queue to NULL", QueueUserAPC(apc, NULL, 1)); P_VAL("queue to event", QueueUserAPC(apc, never, 1));
}
typedef BOOL (WINAPI *Apc2)(PAPCFUNC, HANDLE, ULONG_PTR, int);
static void apcs2(void) {
    Apc2 q = (Apc2)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "QueueUserAPC2"); HANDLE h; if (!q) { P_SKIP("QueueUserAPC2"); return; } n_apc = 0;
    P_VAL("flags 0", q(apc, GetCurrentThread(), 1, 0)); P_NUM("flags 0 waits", n_apc); SleepEx(0, TRUE); P_NUM("flags 0 ran", n_apc); P_VAL("bad flags", q(apc, GetCurrentThread(), 1, 0x100)); SleepEx(0, TRUE); n_apc = 0;
    BOOL ok; P_VAL("special to self", ok = q(apc, GetCurrentThread(), 1, 1)); if (!ok) return; P_NUM("special to self ran at once", n_apc); SleepEx(0, TRUE);
    n_apc = 0; stop = 0; h = go(busy, NULL); Sleep(60); P_VAL("special to busy thread", q(apc, h, 1, 1)); Sleep(150); P_NUM("special ran in busy thread", n_apc); stop = 1; join(h);
    n_apc = 0; h = go(alertable, (void *)5); Sleep(80); P_VAL("special to plain Sleep", q(apc, h, 1, 1)); Sleep(150); P_NUM("special ran in plain Sleep", n_apc); P_NUM("plain Sleep result", join(h));
}
// ReadFileEx và WriteFileEx báo xong bằng APC
static volatile LONG io_n; static DWORD io_err, io_bytes; static OVERLAPPED *io_ov;
static void CALLBACK io_done(DWORD e, DWORD n, OVERLAPPED *o) { io_n++; io_err = e; io_bytes = n; io_ov = o; }
static void io_apcs(void) {
    char b[64] = "vigil probe apc"; OVERLAPPED o; HANDLE f = CreateFileW(L"vigil_probe_apc.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL); P_NUM("file", f != INVALID_HANDLE_VALUE); if (f == INVALID_HANDLE_VALUE) return;
    memset(&o, 0, sizeof o); P_NUM("WriteFileEx", WriteFileEx(f, b, 15, &o, io_done)); P_NUM("not before alertable wait", io_n); P_NUM("wait", SleepEx(3000, TRUE)); printf("write done = %ld err %lu bytes %lu same %d\n", io_n, io_err, io_bytes, io_ov == &o);
    memset(&o, 0, sizeof o); memset(b, 0, sizeof b); o.Offset = 6; P_NUM("ReadFileEx", ReadFileEx(f, b, 40, &o, io_done)); P_NUM("wait read", SleepEx(3000, TRUE)); printf("read done = %ld err %lu bytes %lu\n", io_n, io_err, io_bytes); P_STR("read data", b);
    memset(&o, 0, sizeof o); o.Offset = 1000; SetLastError(0); BOOL ok = ReadFileEx(f, b, 40, &o, io_done); P_NUM("ReadFileEx past end", ok); P_NUM("past end error", GetLastError()); P_NUM("wait past end", SleepEx(200, TRUE)); printf("past end = %ld err %lu bytes %lu\n", io_n, io_err, io_bytes); CloseHandle(f);
}

// ---- timer chờ được ----
static LARGE_INTEGER in_ms(double ms) { LARGE_INTEGER l; l.QuadPart = -(LONGLONG)(ms * 10000); return l; }
static volatile LONG t_n, t_arg, t_time, t_thread;
static void CALLBACK t_apc(void *a, DWORD lo, DWORD hi) { t_n++; t_arg = (LONG)(LONG_PTR)a; t_time = lo || hi; t_thread = GetCurrentThreadId(); }
static void timers(void) {
    static const DWORD fl[] = { 0, CREATE_WAITABLE_TIMER_MANUAL_RESET, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, CREATE_WAITABLE_TIMER_MANUAL_RESET | CREATE_WAITABLE_TIMER_HIGH_RESOLUTION }; LARGE_INTEGER d; HANDLE t; char k[80];
    for (int i = 0; i < 4; i++) {
#define T(what, expr) do { sprintf(k, "timer %d: %s", i, what); P_VAL(k, expr); } while (0)
        sprintf(k, "timer %d: create", i); P_OK(k, t = CreateWaitableTimerExW(NULL, NULL, fl[i], TIMER_ALL_ACCESS)); if (!t) continue;
        T("never set", WaitForSingleObject(t, 0)); d = in_ms(30); T("set 30 ms", SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE)); T("too early", WaitForSingleObject(t, 0)); T("fires", WaitForSingleObject(t, 3000)); T("state after", WaitForSingleObject(t, 0));
        d.QuadPart = 0; T("due 0", SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE)); T("due 0 fires", WaitForSingleObject(t, 500)); d.QuadPart = 1; T("long past", SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE)); T("long past fires", WaitForSingleObject(t, 500));
        d = in_ms(5000); T("set far", SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE)); T("setting clears", WaitForSingleObject(t, 0)); T("cancel", CancelWaitableTimer(t)); T("cancel twice", CancelWaitableTimer(t)); T("cancel does not signal", WaitForSingleObject(t, 20));
        d = in_ms(10); SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE); Sleep(60); CancelWaitableTimer(t); T("cancel after firing keeps signal", WaitForSingleObject(t, 0));
        d = in_ms(10); SetWaitableTimer(t, &d, 15, NULL, NULL, FALSE); int n = 0; for (int j = 0; j < 5; j++) { n += WaitForSingleObject(t, 2000) == 0; } T("periodic", n); CancelWaitableTimer(t); T("negative period", SetWaitableTimer(t, &d, -1, NULL, NULL, FALSE));
        t_n = 0; T("with routine", SetWaitableTimer(t, &d, 0, t_apc, (void *)42, FALSE)); T("routine wait", SleepEx(300, TRUE)); T("routine ran", t_n); CloseHandle(t);
    }
#undef T
    t = CreateWaitableTimerW(NULL, FALSE, NULL); t_n = 0; d = in_ms(10); SetWaitableTimer(t, &d, 20, t_apc, (void *)42, FALSE); while (t_n < 3 && SleepEx(1000, TRUE) == WAIT_IO_COMPLETION) ; P_NUM("periodic routine", t_n >= 3); P_NUM("routine argument", t_arg); P_NUM("routine time set", t_time); P_NUM("routine on setting thread", t_thread == (LONG)GetCurrentThreadId());
    Sleep(60); LONG was = t_n; CancelWaitableTimer(t); P_VAL("cancel drops queued routine", SleepEx(50, TRUE)); P_NUM("no more routines", t_n - was); d = in_ms(10); SetWaitableTimer(t, &d, 0, t_apc, NULL, FALSE); Sleep(60); was = t_n; SleepEx(0, TRUE); P_NUM("late alertable wait still runs it", t_n - was);
    SetWaitableTimer(t, &d, 0, t_apc, NULL, FALSE); Sleep(60); CloseHandle(t); was = t_n; P_VAL("close drops queued routine", SleepEx(50, TRUE)); P_NUM("after close", t_n - was);
    HANDLE a = CreateWaitableTimerW(NULL, TRUE, L"VigilProbeT1"), b; P_OK("open timer", b = OpenWaitableTimerW(SYNCHRONIZE, FALSE, L"VigilProbeT1")); d.QuadPart = 0; P_VAL("set without right", SetWaitableTimer(b, &d, 0, NULL, NULL, FALSE)); P_VAL("set by owner", SetWaitableTimer(a, &d, 0, NULL, NULL, FALSE)); P_VAL("seen by other handle", WaitForSingleObject(b, 500)); CloseHandle(a); if (b) CloseHandle(b);
    P_OK("SetWaitableTimerEx", (t = CreateWaitableTimerW(NULL, FALSE, NULL), d = in_ms(5), SetWaitableTimerEx(t, &d, 0, NULL, NULL, NULL, 10))); P_VAL("Ex fires", WaitForSingleObject(t, 2000)); HANDLE two[2]; two[0] = t; two[1] = CreateEventW(NULL, TRUE, TRUE, NULL); d = in_ms(40); SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE); P_VAL("timer and event, all", WaitForMultipleObjects(2, two, TRUE, 2000)); P_VAL("timer consumed", WaitForSingleObject(t, 0)); CloseHandle(two[1]);
    P_VAL("set event as timer", SetWaitableTimer(never, &d, 0, NULL, NULL, FALSE)); P_VAL("wait on set timer changed earlier", (d = in_ms(3000), SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE), d = in_ms(20), SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE), WaitForSingleObject(t, 1000))); CloseHandle(t);
}
// Độ mịn: lấy lần tốt nhất trong nhiều lần để máy bận không làm lệch
static void precision(void) {
    HANDLE t = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS), e = CreateEventW(NULL, FALSE, FALSE, NULL); double best = 1e9, low = 1e9; LARGE_INTEGER d; if (!t) { P_SKIP("high resolution timer"); return; }
    for (int i = 0; i < 40; i++) { d = in_ms(1); double s = now(); SetWaitableTimer(t, &d, 0, NULL, NULL, FALSE); WaitForSingleObject(t, 1000); s = now() - s; if (s < best) best = s; } P_NUM("high resolution 1 ms best under 3 ms", best < 3); P_NUM("high resolution never early", best > 0.9);
    timeBeginPeriod(1); best = 1e9; for (int i = 0; i < 40; i++) { double s = now(); Sleep(1); s = now() - s; if (s < best) best = s; } P_NUM("Sleep(1) best under 3 ms", best < 3); best = 1e9; for (int i = 0; i < 20; i++) { double s = now(); WaitForSingleObject(e, 5); s = now() - s; if (s < best) best = s; } P_NUM("wait 5 ms best under 8 ms", best < 8); P_NUM("wait 5 ms not half", best > 3.5);
    for (int i = 0; i < 20; i++) { double s = now(); Sleep(20); s = now() - s; if (s < low) low = s; } P_NUM("Sleep(20) best 19..24 ms", low > 19 && low < 24); double s = now(); for (int i = 0; i < 1000; i++) Sleep(0); P_NUM("1000 Sleep(0) under 1 s", now() - s < 1000); timeEndPeriod(1); CloseHandle(t); CloseHandle(e);
}

// ---- hàng timer ----
static volatile LONG q_n, q_fired, q_arg, q_thread, q_sum;
static void CALLBACK q_cb(void *p, BOOLEAN fired) { q_fired = fired; q_arg = (LONG)(LONG_PTR)p; q_thread = GetCurrentThreadId(); InterlockedIncrement(&q_n); }
static void CALLBACK q_slow(void *p, BOOLEAN f) { (void)f; Sleep(200); InterlockedExchangeAdd(&q_sum, (LONG)(LONG_PTR)p); }
static void queues(void) {
    HANDLE q, t = NULL; P_OK("CreateTimerQueue", q = CreateTimerQueue()); P_VAL("one shot", CreateTimerQueueTimer(&t, q, q_cb, (void *)11, 20, 0, 0)); until(&q_n, 1); Sleep(60); P_NUM("fired once", q_n); P_NUM("fired flag", q_fired); P_NUM("argument", q_arg); P_NUM("other thread", q_thread != (LONG)GetCurrentThreadId());
    P_VAL("rearm by change", ChangeTimerQueueTimer(q, t, 20, 0)); until(&q_n, 2); P_NUM("fired by change", q_n); P_VAL("delete, wait", DeleteTimerQueueTimer(q, t, INVALID_HANDLE_VALUE)); q_n = 0;
    P_VAL("periodic", CreateTimerQueueTimer(&t, q, q_cb, NULL, 0, 20, WT_EXECUTEINTIMERTHREAD)); until(&q_n, 4); P_NUM("at least 4", q_n >= 4); P_VAL("stop by change", ChangeTimerQueueTimer(q, t, INFINITE, 0)); Sleep(60); LONG was = q_n; Sleep(80); P_NUM("stopped", q_n - was); P_VAL("delete periodic", DeleteTimerQueueTimer(q, t, INVALID_HANDLE_VALUE)); q_n = 0;
    P_VAL("only once with period", CreateTimerQueueTimer(&t, q, q_cb, NULL, 10, 10, WT_EXECUTEONLYONCE)); Sleep(150); P_NUM("only once fired", q_n); P_VAL("delete only once", DeleteTimerQueueTimer(q, t, INVALID_HANDLE_VALUE)); q_n = 0;
    P_VAL("default queue", CreateTimerQueueTimer(&t, NULL, q_cb, NULL, 5, 0, WT_EXECUTEDEFAULT)); until(&q_n, 1); P_NUM("default queue fired", q_n); P_VAL("delete default", DeleteTimerQueueTimer(NULL, t, INVALID_HANDLE_VALUE));
    q_sum = 0; CreateTimerQueueTimer(&t, q, q_slow, (void *)3, 0, 0, WT_EXECUTELONGFUNCTION); Sleep(60); P_VAL("delete while running, no wait", DeleteTimerQueueTimer(q, t, NULL)); P_NUM("did not wait", q_sum); Sleep(300); P_NUM("callback finished", q_sum);
    HANDLE e = CreateEventW(NULL, TRUE, FALSE, NULL); q_sum = 0; CreateTimerQueueTimer(&t, q, q_slow, (void *)4, 0, 0, 0); Sleep(60); P_VAL("delete with event", DeleteTimerQueueTimer(q, t, e)); P_VAL("event not yet", WaitForSingleObject(e, 0)); P_VAL("event later", WaitForSingleObject(e, 2000)); P_NUM("event after callback", q_sum); ResetEvent(e);
    P_VAL("delete NULL timer", DeleteTimerQueueTimer(q, NULL, NULL)); q_n = 0; CreateTimerQueueTimer(&t, q, q_cb, NULL, 300, 0, 0); P_VAL("delete queue with event", DeleteTimerQueueEx(q, e)); P_VAL("queue event", WaitForSingleObject(e, 2000)); Sleep(400); P_NUM("pending timer dropped", q_n); CloseHandle(e); q = CreateTimerQueue(); q_sum = 0; CreateTimerQueueTimer(&t, q, q_slow, (void *)5, 0, 0, 0); Sleep(60); P_VAL("delete queue, wait", DeleteTimerQueueEx(q, INVALID_HANDLE_VALUE)); P_NUM("waited for callback", q_sum);
}

// ---- timer đa phương tiện ----
static volatile LONG m_n, m_id, m_user, m_rest, m_prio, m_thread; static HANDLE m_ev;
static void CALLBACK m_cb(UINT id, UINT msg, DWORD_PTR user, DWORD_PTR a, DWORD_PTR b) { m_id = id; m_user = (LONG)user; m_rest = msg | (LONG)a | (LONG)b; m_prio = GetThreadPriority(GetCurrentThread()); m_thread = GetCurrentThreadId(); InterlockedIncrement(&m_n); }
static void CALLBACK m_self(UINT id, UINT msg, DWORD_PTR user, DWORD_PTR a, DWORD_PTR b) { (void)msg; (void)user; (void)a; (void)b; if (InterlockedIncrement(&m_n) == 3) timeKillEvent(id); }
static void CALLBACK m_block(UINT id, UINT msg, DWORD_PTR user, DWORD_PTR a, DWORD_PTR b) { (void)id; (void)msg; (void)user; (void)a; (void)b; Sleep(200); }
static void multimedia(void) {
    TIMECAPS c; UINT id; memset(&c, 0, sizeof c); P_NUM("caps", timeGetDevCaps(&c, sizeof c)); P_NUM("min", c.wPeriodMin); P_NUM("max", c.wPeriodMax); P_NUM("caps size 4", timeGetDevCaps(&c, 4)); P_NUM("begin 0", timeBeginPeriod(0)); P_NUM("begin 1", timeBeginPeriod(1)); P_NUM("end 2 without begin", timeEndPeriod(2)); P_NUM("end 1", timeEndPeriod(1)); P_NUM("end 1 again", timeEndPeriod(1)); P_NUM("begin 1000000", timeBeginPeriod(1000000)); P_NUM("end 1000000", timeEndPeriod(1000000)); P_NUM("begin 1000001", timeBeginPeriod(1000001));
    id = timeSetEvent(10, 0, m_cb, 77, TIME_ONESHOT); P_NUM("one shot", id != 0); until(&m_n, 1); Sleep(60); P_NUM("fired once", m_n); P_NUM("id matches", m_id == (LONG)id); P_NUM("user", m_user); P_NUM("reserved zero", m_rest); P_NUM("thread priority", m_prio); P_NUM("other thread", m_thread != (LONG)GetCurrentThreadId()); P_NUM("kill after firing", timeKillEvent(id)); P_NUM("kill unknown", timeKillEvent(0x7777)); P_NUM("kill 0", timeKillEvent(0));
    m_n = 0; id = timeSetEvent(5, 1, m_cb, 0, TIME_PERIODIC | TIME_KILL_SYNCHRONOUS); P_NUM("periodic", id != 0); until(&m_n, 10); P_NUM("ten ticks", m_n >= 10); P_NUM("kill periodic", timeKillEvent(id)); LONG was = m_n; Sleep(60); P_NUM("stopped", m_n - was); m_n = 0; id = timeSetEvent(5, 1, m_self, 0, TIME_PERIODIC); until(&m_n, 3); Sleep(60); P_NUM("killed itself after", m_n);
    m_ev = CreateEventW(NULL, FALSE, FALSE, NULL); id = timeSetEvent(20, 0, (LPTIMECALLBACK)m_ev, 0, TIME_ONESHOT | TIME_CALLBACK_EVENT_SET); P_NUM("event timer", id != 0); P_VAL("event set", WaitForSingleObject(m_ev, 2000)); id = timeSetEvent(20, 0, (LPTIMECALLBACK)m_ev, 0, TIME_PERIODIC | TIME_CALLBACK_EVENT_PULSE); int n = 0; for (int i = 0; i < 3; i++) n += WaitForSingleObject(m_ev, 1000) == 0; P_NUM("event pulses", n); timeKillEvent(id); CloseHandle(m_ev);
    P_NUM("delay 0", (id = timeSetEvent(0, 0, m_cb, 0, TIME_ONESHOT)) != 0); if (id) { Sleep(30); timeKillEvent(id); } P_NUM("delay 1000001", (id = timeSetEvent(1000001, 0, m_cb, 0, TIME_ONESHOT)) != 0); if (id) timeKillEvent(id);
    UINT ids[40]; n = 0; for (int i = 0; i < 40; i++) n += (ids[i] = timeSetEvent(5000, 0, m_cb, 0, TIME_ONESHOT)) != 0; P_NUM("40 timers at once", n); for (int i = 0; i < 40; i++) if (ids[i]) timeKillEvent(ids[i]);
    m_n = 0; timeSetEvent(1, 0, m_block, 0, TIME_ONESHOT); id = timeSetEvent(30, 0, m_cb, 0, TIME_ONESHOT); Sleep(120); P_NUM("other timer while a callback blocks", m_n); Sleep(200); P_NUM("later", m_n);
    DWORD a = timeGetTime(), b = GetTickCount(); P_NUM("timeGetTime near GetTickCount", (int)(a - b) < 40 && (int)(a - b) > -40);
}
PROBE_MAIN({ "apcs", apcs }, { "apcs2", apcs2 }, { "io_apcs", io_apcs }, { "timers", timers }, { "precision", precision }, { "queues", queues }, { "multimedia", multimedia })
