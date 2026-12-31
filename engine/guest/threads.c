// Bài kiểm luồng và đồng bộ. Chạy như một EXE Windows; mã thoát là số phép kiểm sai.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif

static LONG fails, passed;
static void check(int ok, const char *what) {
    if (ok) InterlockedIncrement(&passed); else InterlockedIncrement(&fails);
    printf("%s %s\n", ok ? "ok " : "SAI", what); fflush(stdout);
}
static double now(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / f.QuadPart; }
static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static void join(HANDLE h) { WaitForSingleObject(h, INFINITE); CloseHandle(h); }

// ---- luồng ----
static DWORD WINAPI ret_plus(void *p) { return (DWORD)(ULONG_PTR)p + 1; }
static volatile int never_zero = 1;
static void __attribute__((noinline)) deep_exit(int n) { volatile char pad[64]; pad[0] = (char)n; if (n && never_zero) deep_exit(n - 1); else if (never_zero) ExitThread(77); pad[1] = pad[0]; }
static DWORD WINAPI exits(void *p) { (void)p; deep_exit(20); return 1; }
static DWORD WINAPI report_id(void *p) { *(DWORD *)p = GetCurrentThreadId(); return 0; }
static void t_threads(void) {
    DWORD code = 0, id = 0, seen = 0;
    HANDLE h = go(ret_plus, (void *)41);
    check(h != NULL && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &code) && code == 42, "CreateThread, mã trả về");
    check(WaitForSingleObject(h, 0) == WAIT_OBJECT_0, "luồng xong thì báo mãi");
    CloseHandle(h);
    h = go(exits, NULL); WaitForSingleObject(h, 5000); GetExitCodeThread(h, &code); CloseHandle(h);
    check(code == 77, "ExitThread từ giữa nhiều khung");
    h = CreateThread(NULL, 0, report_id, &seen, CREATE_SUSPENDED, &id);
    Sleep(20);
    check(seen == 0 && GetExitCodeThread(h, &code) && code == STILL_ACTIVE, "CREATE_SUSPENDED chưa chạy");
    HANDLE o = OpenThread(THREAD_ALL_ACCESS, FALSE, id);
    check(o && GetThreadId(o) == id, "OpenThread"); if (o) CloseHandle(o);
    check(ResumeThread(h) == 1, "ResumeThread trả về 1");
    WaitForSingleObject(h, 5000); CloseHandle(h);
    check(seen == id && id != GetCurrentThreadId(), "số hiệu luồng");
    check(SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL) && GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL, "độ ưu tiên");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    FILETIME a, b, k, u;
    check(GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u) && (a.dwLowDateTime || a.dwHighDateTime), "GetThreadTimes");
    HANDLE many[32]; int ok = 1;
    for (int i = 0; i < 32; i++) many[i] = go(ret_plus, (void *)(ULONG_PTR)i);
    ok = WaitForMultipleObjects(32, many, TRUE, 10000) == WAIT_OBJECT_0;
    for (int i = 0; i < 32; i++) { GetExitCodeThread(many[i], &code); ok &= code == (DWORD)i + 1; CloseHandle(many[i]); }
    check(ok, "32 luồng, chờ tất cả");
}

// ---- event, mutex, semaphore ----
typedef struct { HANDLE a, b; volatile LONG n; } Pair;
static DWORD WINAPI auto_waiter(void *p) { Pair *s = p; if (WaitForSingleObject(s->a, 3000) == WAIT_OBJECT_0) InterlockedIncrement(&s->n); return 0; }
static DWORD WINAPI hold_mutex(void *p) { return WaitForSingleObject(*(HANDLE *)p, 1000); } // thoát mà không nhả
static DWORD WINAPI set_later(void *p) { Sleep(30); SetEvent(*(HANDLE *)p); return 0; }
static DWORD WINAPI pingpong(void *p) { Pair *s = p; for (int i = 0; i < 20000; i++) { WaitForSingleObject(s->a, INFINITE); s->n++; SetEvent(s->b); } return 0; }
static void t_objects(void) {
    Pair s = { CreateEventA(NULL, FALSE, FALSE, NULL), NULL, 0 }; HANDLE h[4];
    for (int i = 0; i < 4; i++) h[i] = go(auto_waiter, &s);
    Sleep(30); SetEvent(s.a); Sleep(30);
    check(s.n == 1, "event tự hạ chỉ thả một luồng");
    for (int i = 0; i < 3; i++) { SetEvent(s.a); Sleep(10); }
    WaitForMultipleObjects(4, h, TRUE, 5000); check(s.n == 4, "event tự hạ thả đủ bốn luồng");
    for (int i = 0; i < 4; i++) CloseHandle(h[i]);
    HANDLE m = CreateEventW(NULL, TRUE, FALSE, L"vg-kiem"), m2 = CreateEventW(NULL, TRUE, FALSE, L"vg-kiem");
    check(m2 && GetLastError() == ERROR_ALREADY_EXISTS, "event trùng tên");
    SetEvent(m); check(WaitForSingleObject(m2, 0) == 0 && WaitForSingleObject(m2, 0) == 0, "event thủ công giữ trạng thái, chung qua tên");
    ResetEvent(m2); check(WaitForSingleObject(m, 0) == WAIT_TIMEOUT, "ResetEvent");
    HANDLE op = OpenEventA(EVENT_ALL_ACCESS, FALSE, "vg-kiem"); check(op != NULL, "OpenEvent"); CloseHandle(op); CloseHandle(m); CloseHandle(m2);
    check(OpenEventA(EVENT_ALL_ACCESS, FALSE, "vg-kiem") == NULL && GetLastError() == ERROR_FILE_NOT_FOUND, "đóng hết thì mất tên");
    double t = now(); DWORD r = WaitForSingleObject(s.a, 50); t = now() - t;
    check(r == WAIT_TIMEOUT && t > 0.045 && t < 0.5, "hết giờ 50 ms");

    HANDLE mu = CreateMutexA(NULL, TRUE, NULL);
    check(WaitForSingleObject(mu, 0) == 0 && ReleaseMutex(mu) && ReleaseMutex(mu) && !ReleaseMutex(mu) && GetLastError() == ERROR_NOT_OWNER, "mutex vào lại được");
    HANDLE th = go(hold_mutex, &mu); join(th);
    check(WaitForSingleObject(mu, 1000) == WAIT_ABANDONED, "mutex bị bỏ rơi"); ReleaseMutex(mu);
    check(WaitForSingleObject(mu, 0) == WAIT_OBJECT_0, "chỉ báo bỏ rơi một lần"); ReleaseMutex(mu); CloseHandle(mu);

    LONG old = -1; HANDLE se = CreateSemaphoreA(NULL, 2, 5, NULL);
    check(WaitForSingleObject(se, 0) == 0 && WaitForSingleObject(se, 0) == 0 && WaitForSingleObject(se, 0) == WAIT_TIMEOUT, "semaphore đếm xuống");
    check(ReleaseSemaphore(se, 5, &old) && old == 0 && !ReleaseSemaphore(se, 1, NULL) && GetLastError() == ERROR_TOO_MANY_POSTS, "semaphore có trần"); CloseHandle(se);
    check(WaitForSingleObject((HANDLE)0x7777, 0) == WAIT_FAILED && GetLastError() == ERROR_INVALID_HANDLE, "handle sai");

    HANDLE ev[3] = { CreateEventA(NULL, FALSE, FALSE, NULL), CreateEventA(NULL, FALSE, FALSE, NULL), CreateEventA(NULL, FALSE, FALSE, NULL) };
    SetEvent(ev[1]); check(WaitForMultipleObjects(3, ev, FALSE, 100) == WAIT_OBJECT_0 + 1, "chờ một trong ba");
    SetEvent(ev[0]); SetEvent(ev[1]);
    check(WaitForMultipleObjects(3, ev, TRUE, 20) == WAIT_TIMEOUT && WaitForSingleObject(ev[0], 0) == 0 && WaitForSingleObject(ev[1], 0) == 0, "chờ cả ba: thiếu một thì không lấy gì");
    SetEvent(ev[0]); SetEvent(ev[1]); th = go(set_later, &ev[2]);
    check(WaitForMultipleObjects(3, ev, TRUE, 5000) == WAIT_OBJECT_0 && WaitForSingleObject(ev[0], 0) == WAIT_TIMEOUT, "chờ cả ba: đủ thì lấy hết"); join(th);
    th = go(set_later, &ev[1]);
    check(SignalObjectAndWait(ev[0], ev[1], 5000, FALSE) == 0 && WaitForSingleObject(ev[0], 0) == 0, "SignalObjectAndWait"); join(th);

    Pair pp = { ev[0], ev[1], 0 }; th = go(pingpong, &pp); t = now();
    for (int i = 0; i < 20000; i++) { SetEvent(pp.a); WaitForSingleObject(pp.b, INFINITE); }
    t = now() - t; join(th); check(pp.n == 20000, "bóng bàn hai event");
    printf("    một lượt đi về: %.2f us\n", t / 20000 * 1e6);
    for (int i = 0; i < 3; i++) CloseHandle(ev[i]);
    CloseHandle(s.a);
}

// ---- timer và APC ----
static volatile LONG apc_sum; static HANDLE never;
static void CALLBACK on_apc(ULONG_PTR v) { apc_sum += (LONG)v; }
static void CALLBACK on_timer_apc(void *p, DWORD lo, DWORD hi) { *(int *)p = lo || hi; }
static DWORD WINAPI alert_wait(void *p) { (void)p; return WaitForSingleObjectEx(never, 5000, TRUE); }
static void t_timers(void) {
    HANDLE w = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); LARGE_INTEGER d; d.QuadPart = -200000;
    double t = now(); check(w && SetWaitableTimer(w, &d, 0, NULL, NULL, FALSE) && WaitForSingleObject(w, 2000) == 0, "waitable timer");
    t = now() - t; check(t > 0.018 && t < 0.3, "timer đúng 20 ms"); printf("    timer 20 ms nổ sau %.3f ms\n", t * 1e3);
    check(WaitForSingleObject(w, 0) == WAIT_TIMEOUT, "timer tự hạ");
    d.QuadPart = -50000; SetWaitableTimer(w, &d, 5, NULL, NULL, FALSE);
    int n = 0; for (int i = 0; i < 5; i++) n += WaitForSingleObject(w, 1000) == 0; check(n == 5, "timer lặp");
    CancelWaitableTimer(w);
    int fired = 0; d.QuadPart = -100000;
    check(!SetWaitableTimer(w, &d, 0, on_timer_apc, &fired, FALSE) && GetLastError() == ERROR_INVALID_PARAMETER, "timer độ phân giải cao từ chối APC");
    check(SleepEx(30, TRUE) == 0 && !fired, "không có APC sau khi đặt timer thất bại");
    CloseHandle(w);
    w = CreateWaitableTimerW(NULL, FALSE, NULL);
    check(w && SetWaitableTimer(w, &d, 0, on_timer_apc, &fired, FALSE), "đặt APC cho timer thường");
    check(SleepEx(2000, TRUE) == WAIT_IO_COMPLETION && fired, "timer gọi lại bằng APC"); CloseHandle(w);
    QueueUserAPC(on_apc, GetCurrentThread(), 5); QueueUserAPC(on_apc, GetCurrentThread(), 7);
    Sleep(1); check(apc_sum == 0, "Sleep thường không chạy APC");
    check(SleepEx(0, TRUE) == WAIT_IO_COMPLETION && apc_sum == 12, "SleepEx chạy hết APC");
    never = CreateEventA(NULL, FALSE, FALSE, NULL); HANDLE h = go(alert_wait, NULL); Sleep(20); QueueUserAPC(on_apc, h, 100);
    WaitForSingleObject(h, 5000); DWORD code; GetExitCodeThread(h, &code); check(code == WAIT_IO_COMPLETION && apc_sum == 112, "APC cắt ngang lượt chờ"); CloseHandle(h); CloseHandle(never);
}

// ---- critical section, SRW, condition variable ----
static CRITICAL_SECTION cs; static SRWLOCK srw = SRWLOCK_INIT; static volatile LONG64 shared_n, shared_m; static int rounds, kind;
static DWORD WINAPI hammer(void *p) {
    (void)p;
    for (int i = 0; i < rounds; i++) {
        if (kind == 0) { EnterCriticalSection(&cs); shared_n++; LeaveCriticalSection(&cs); }
        else if (kind == 1) { AcquireSRWLockExclusive(&srw); shared_n++; ReleaseSRWLockExclusive(&srw); }
        else if (i % 8) { AcquireSRWLockShared(&srw); if (shared_n != shared_m) InterlockedIncrement(&fails); ReleaseSRWLockShared(&srw); }
        else { AcquireSRWLockExclusive(&srw); shared_n++; shared_m++; ReleaseSRWLockExclusive(&srw); }
    }
    return 0;
}
static DWORD WINAPI try_cs(void *p) { BOOL a = TryEnterCriticalSection(p); if (a) LeaveCriticalSection(p); return a; }
static DWORD WINAPI try_srw(void *p) { BOOL a = TryAcquireSRWLockShared(p); if (a) ReleaseSRWLockShared(p); BOOL b = TryAcquireSRWLockExclusive(p); if (b) ReleaseSRWLockExclusive(p); return a | b << 1; }
static DWORD run(LPTHREAD_START_ROUTINE f, void *p) { DWORD c; HANDLE h = go(f, p); WaitForSingleObject(h, 5000); GetExitCodeThread(h, &c); CloseHandle(h); return c; }

enum { CAP = 16, ITEMS = 40000 };
static int queue_[CAP], q_head, q_len; static CONDITION_VARIABLE not_full = CONDITION_VARIABLE_INIT, not_empty = CONDITION_VARIABLE_INIT; static volatile LONG64 got_sum; static volatile LONG got_n;
static DWORD WINAPI producer(void *p) {
    int base = (int)(INT_PTR)p;
    for (int i = 0; i < ITEMS; i++) {
        EnterCriticalSection(&cs);
        while (q_len == CAP) SleepConditionVariableCS(&not_full, &cs, INFINITE);
        queue_[(q_head + q_len++) % CAP] = base + i;
        LeaveCriticalSection(&cs); WakeConditionVariable(&not_empty);
    }
    return 0;
}
static DWORD WINAPI consumer(void *p) {
    (void)p;
    for (;;) {
        EnterCriticalSection(&cs);
        while (!q_len) SleepConditionVariableCS(&not_empty, &cs, INFINITE);
        int v = queue_[q_head]; q_head = (q_head + 1) % CAP; q_len--;
        LeaveCriticalSection(&cs); WakeConditionVariable(&not_full);
        if (v < 0) return 0;
        InterlockedAdd64(&got_sum, v); InterlockedIncrement(&got_n);
    }
}
static int gate; static CONDITION_VARIABLE gate_cv; static volatile LONG through;
static DWORD WINAPI wait_gate(void *p) {
    if (p) { AcquireSRWLockExclusive(&srw); while (!gate) SleepConditionVariableSRW(&gate_cv, &srw, INFINITE, 0); through++; ReleaseSRWLockExclusive(&srw); }
    else { AcquireSRWLockShared(&srw); while (!gate) SleepConditionVariableSRW(&gate_cv, &srw, INFINITE, CONDITION_VARIABLE_LOCKMODE_SHARED); InterlockedIncrement(&through); ReleaseSRWLockShared(&srw); }
    return 0;
}
static DWORD WINAPI wait_gate_cs(void *p) { (void)p; EnterCriticalSection(&cs); while (!gate) SleepConditionVariableCS(&gate_cv, &cs, INFINITE); through++; LeaveCriticalSection(&cs); return 0; }
static CRITICAL_SECTION separate[2];
static volatile LONG sent[2], seen[2], both_zero;
static SYNCHRONIZATION_BARRIER phase;
static DWORD WINAPI dekker_cs(void *arg) {
    int k = (int)(INT_PTR)arg;
    for (int i = 0; i < 5000; i++) {
        sent[k] = 0;
        EnterSynchronizationBarrier(&phase, 0);
        sent[k] = 1;
        EnterCriticalSection(&separate[k]);
        LeaveCriticalSection(&separate[k]);
        seen[k] = sent[1-k];
        EnterSynchronizationBarrier(&phase, 0);
        if (!k && !seen[0] && !seen[1]) both_zero++;
    }
    return 0;
}
static void t_cs_order(void) {
    InitializeSynchronizationBarrier(&phase, 2, -1);
    for (int k = 0; k < 2; k++) InitializeCriticalSection(&separate[k]);
    HANDLE h = go(dekker_cs, (void *)1);
    if (!h) { check(0, "tạo luồng Dekker"); return; }
    dekker_cs(NULL); join(h);
    check(!both_zero, "x64 Dekker qua hai critical section riêng");
    DeleteSynchronizationBarrier(&phase);
    for (int k = 0; k < 2; k++) {
        DeleteCriticalSection(&separate[k]);
        InitializeCriticalSection(&separate[k]);
        EnterCriticalSection(&separate[k]);
        BOOL ok = TryEnterCriticalSection(&separate[k]);
        check(ok, "TryEnter lồng sau Delete và khởi tạo lại");
        if (ok) LeaveCriticalSection(&separate[k]);
        LeaveCriticalSection(&separate[k]);
        DeleteCriticalSection(&separate[k]);
    }
}
#ifdef _WIN64
static void *volatile iat_return;
static void WINAPI iat_hook(CRITICAL_SECTION *s) {
    (void)s;
    iat_return = __builtin_return_address(0);
}
static void test_lock_iat(CRITICAL_SECTION *s) {
    // sub rsp,28h / call [rip+4086] / add rsp,28h / ret. Ô đích ở trang riêng.
    static const unsigned char body[] = { 0x48,0x83,0xec,0x28,0xff,0x15,0xf6,0x0f,0,0,0x48,0x83,0xc4,0x28,0xc3 };
    unsigned char *p = VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!p) { check(0, "cấp mã thử IAT"); return; }
    memcpy(p, body, sizeof body);
    typedef void (WINAPI *Call)(CRITICAL_SECTION *);
    Call volatile *cell = (Call volatile *)(p + 4096);
    Call call = (Call)(ULONG_PTR)p;
    *cell = EnterCriticalSection;
    FlushInstructionCache(GetCurrentProcess(), p, sizeof body);
    call(s);
    check(s->RecursionCount == 1, "IAT Enter");
    *cell = iat_hook;
    call(s);
    check(iat_return == p + 10 && s->RecursionCount == 1, "đổi IAT và giữ địa chỉ về");
    *cell = LeaveCriticalSection;
    call(s);
    check(!s->RecursionCount, "đổi IAT sang Leave");
    // Móc hàm kiểu vá 5 byte đầu: chỗ gọi đã dịch vẫn phải đi qua bản vá.
    *cell = EnterCriticalSection;
    for (int i = 0; i < 200; i++) { call(s); LeaveCriticalSection(s); }
    unsigned char *door = (unsigned char *)(ULONG_PTR)EnterCriticalSection, saved[5]; DWORD old;
    unsigned char *near_ = NULL;
    for (ULONG_PTR a = ((ULONG_PTR)door & ~(ULONG_PTR)0xffff) - 0x10000, n = 0; n < 4096 && !near_; n++, a -= 0x10000) near_ = VirtualAlloc((void *)a, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (near_ && VirtualProtect(door, 5, PAGE_EXECUTE_READWRITE, &old)) {
        void *to = (void *)iat_hook; int rel = (int)(near_ - (door + 5));
        near_[0] = 0x48; near_[1] = 0xb8; memcpy(near_ + 2, &to, 8); near_[10] = 0xff; near_[11] = 0xe0; // mov rax, hook / jmp rax
        memcpy(saved, door, 5); iat_return = NULL;
        door[0] = 0xe9; memcpy(door + 1, &rel, 4); FlushInstructionCache(GetCurrentProcess(), door, 5);
        call(s);
        check(iat_return == p + 10 && !s->RecursionCount, "vá đầu hàm Enter: đi qua bản vá");
        memcpy(door, saved, 5); FlushInstructionCache(GetCurrentProcess(), door, 5); VirtualProtect(door, 5, old, &old);
        call(s); check(s->RecursionCount == 1, "gỡ bản vá: Enter chạy lại"); LeaveCriticalSection(s);
    } else check(0, "chuẩn bị vá đầu hàm Enter");
    if (near_) VirtualFree(near_, 0, MEM_RELEASE);
    VirtualFree(p, 0, MEM_RELEASE);
}
#endif
static CRITICAL_SECTION heavy_cs[2];
static SRWLOCK heavy_rw[2];
static volatile LONG heavy_sum[4];
static HANDLE heavy_start;
static HANDLE cycle_ready;
static DWORD WINAPI cycle_waiter(void *arg) {
    int mode = (int)(INT_PTR)arg;
    SetEvent(cycle_ready);
    if (!mode) {
        EnterCriticalSection(heavy_cs);
        LeaveCriticalSection(heavy_cs);
    } else if (mode == 1) {
        AcquireSRWLockShared(heavy_rw);
        ReleaseSRWLockShared(heavy_rw);
    } else {
        AcquireSRWLockExclusive(heavy_rw);
        ReleaseSRWLockExclusive(heavy_rw);
    }
    return 0;
}
static void heavy_cycles(void) {
    cycle_ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!cycle_ready) ExitProcess(2);
    for (int round = 0; round < 4; round++) for (int mode = 0; mode < 3; mode++) {
        if (!mode) EnterCriticalSection(heavy_cs);
        else if (mode == 1) AcquireSRWLockExclusive(heavy_rw);
        else AcquireSRWLockShared(heavy_rw);
        HANDLE h = go(cycle_waiter, (void *)(INT_PTR)mode);
        if (!h || WaitForSingleObject(cycle_ready, 2000) != WAIT_OBJECT_0) ExitProcess(2);
        Sleep(5);
        if (!mode) LeaveCriticalSection(heavy_cs);
        else if (mode == 1) ReleaseSRWLockExclusive(heavy_rw);
        else ReleaseSRWLockShared(heavy_rw);
        if (WaitForSingleObject(h, 2000) != WAIT_OBJECT_0) ExitProcess(2);
        CloseHandle(h);
        // Không còn người tranh, đủ lượt nguội cả khi vừa chuyền đánh thức.
        for (int i = 0; i < 300; i++) {
            if (!mode) {
                EnterCriticalSection(heavy_cs);
                LeaveCriticalSection(heavy_cs);
            } else if (mode == 1) {
                AcquireSRWLockExclusive(heavy_rw);
                ReleaseSRWLockExclusive(heavy_rw);
            } else {
                AcquireSRWLockShared(heavy_rw);
                ReleaseSRWLockShared(heavy_rw);
            }
        }
    }
    CloseHandle(cycle_ready);
}
static DWORD WINAPI heavy_worker(void *arg) {
    int id = (int)(INT_PTR)arg;
    WaitForSingleObject(heavy_start, INFINITE);
    for (int i = 0; i < 40000; i++) {
        int k = ((i >> 6) + id / 4) & 3;
        if (k < 2) EnterCriticalSection(&heavy_cs[k]);
        else AcquireSRWLockExclusive(&heavy_rw[k-2]);
        LONG v = heavy_sum[k];
        if (!(i & 4095)) Sleep(1);
        heavy_sum[k] = v + 1;
        if (k < 2) LeaveCriticalSection(&heavy_cs[k]);
        else {
            ReleaseSRWLockExclusive(&heavy_rw[k-2]);
            if (!(i & 7)) {
                AcquireSRWLockShared(&heavy_rw[k-2]);
                if (heavy_sum[k] <= v) InterlockedIncrement(&fails);
                ReleaseSRWLockShared(&heavy_rw[k-2]);
            }
        }
    }
    return 0;
}
// WakeAll khi khóa đang bị giữ: cả nhóm bị dời sang hàng chờ của khóa, mỗi lượt nhả phải gọi được người kế.
static CONDITION_VARIABLE herd_cv; static volatile LONG herd_in, herd_go, herd_out;
static DWORD WINAPI herd_cs(void *p) { (void)p; EnterCriticalSection(heavy_cs); herd_in++; while (!herd_go) SleepConditionVariableCS(&herd_cv, heavy_cs, INFINITE); herd_out++; LeaveCriticalSection(heavy_cs); return 0; }
static DWORD WINAPI herd_srw(void *p) { (void)p; AcquireSRWLockExclusive(heavy_rw); herd_in++; while (!herd_go) SleepConditionVariableSRW(&herd_cv, heavy_rw, INFINITE, 0); herd_out++; ReleaseSRWLockExclusive(heavy_rw); return 0; }
static void herd(int srw) {
    int bad = 0;
    for (int r = 0; r < 40 && !bad; r++) {
        HANDLE h[6]; herd_in = herd_go = herd_out = 0; InitializeConditionVariable(&herd_cv);
        for (int i = 0; i < 6; i++) h[i] = go(srw ? herd_srw : herd_cs, NULL);
        for (int i = 0; i < 5000 && herd_in < 6; i++) Sleep(1);
        Sleep(2);
        if (srw) AcquireSRWLockExclusive(heavy_rw); else EnterCriticalSection(heavy_cs);
        herd_go = 1; WakeAllConditionVariable(&herd_cv); Sleep(2);
        if (srw) ReleaseSRWLockExclusive(heavy_rw); else LeaveCriticalSection(heavy_cs);
        bad = WaitForMultipleObjects(6, h, TRUE, 5000) != WAIT_OBJECT_0 || herd_out != 6;
        for (int i = 0; i < 6; i++) CloseHandle(h[i]);
    }
    check(!bad, srw ? "WakeAll dời hàng chờ sang SRW: không ai kẹt" : "WakeAll dời hàng chờ sang critical section: không ai kẹt");
    if (bad) ExitProcess(2);
}
static void t_cs_heavy(void) {
    HANDLE h[8];
    for (int k = 0; k < 2; k++) {
        InitializeCriticalSection(&heavy_cs[k]);
        InitializeSRWLock(&heavy_rw[k]);
    }
#ifdef _WIN64
    test_lock_iat(heavy_cs);
#endif
    herd(0); herd(1);
    heavy_cycles();
    heavy_start = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!heavy_start) ExitProcess(2);
    for (int i = 0; i < 8; i++) {
        h[i] = go(heavy_worker, (void *)(INT_PTR)i);
        if (!h[i]) ExitProcess(2);
    }
    EnterCriticalSection(heavy_cs);
    SetEvent(heavy_start);
    Sleep(5);
    DWORD stopped = SuspendThread(h[0]);
    LeaveCriticalSection(heavy_cs);
    Sleep(2);
    check(stopped == 0 && ResumeThread(h[0]) == 1, "dừng và chạy tiếp khi tranh khóa");
    if (WaitForMultipleObjects(8, h, TRUE, 45000) != WAIT_OBJECT_0) {
        check(0, "quá hạn tranh khóa");
        ExitProcess(2);
    }
    for (int i = 0; i < 8; i++) CloseHandle(h[i]);
    CloseHandle(heavy_start);
    // 625 nhóm mỗi luồng, bốn luồng khởi đầu ở mỗi khóa CS.
    for (int k = 0; k < 4; k++)
        check(heavy_sum[k] == (156 * 8 + (k < 2 ? 4 : 0)) * 64, "đủ lượt từng khóa");
    for (int k = 0; k < 2; k++) {
        SetCriticalSectionSpinCount(&heavy_cs[k], 17); // Windows 11 tự đặt sẵn một số xoay khác 0 khi khởi tạo
        check(SetCriticalSectionSpinCount(&heavy_cs[k], 0) == 17, "giữ SpinCount khi tắc");
        DeleteCriticalSection(&heavy_cs[k]);
    }
}
static void t_locks(void) {
    InitializeCriticalSection(&cs);
    EnterCriticalSection(&cs); EnterCriticalSection(&cs); check(run(try_cs, &cs) == 0, "critical section chặn luồng khác");
    LeaveCriticalSection(&cs); check(run(try_cs, &cs) == 0, "vào hai lần phải ra hai lần"); LeaveCriticalSection(&cs); check(run(try_cs, &cs) == 1, "ra rồi thì luồng khác vào được");
    AcquireSRWLockShared(&srw); check(run(try_srw, &srw) == 1, "SRW đọc chung"); ReleaseSRWLockShared(&srw);
    AcquireSRWLockExclusive(&srw); check(run(try_srw, &srw) == 0, "SRW ghi riêng"); ReleaseSRWLockExclusive(&srw); check(run(try_srw, &srw) == 3, "SRW trống");
    static const char *const names[] = { "critical section", "SRW ghi", "SRW đọc nhiều" };
    for (kind = 0; kind < 3; kind++) for (int n = 1; n <= 8; n *= 2) {
        HANDLE h[8]; shared_n = shared_m = 0; rounds = 200000 / n; double t = now();
        for (int i = 0; i < n; i++) h[i] = go(hammer, NULL);
        WaitForMultipleObjects(n, h, TRUE, INFINITE); t = now() - t;
        for (int i = 0; i < n; i++) CloseHandle(h[i]);
        LONG64 want = kind == 2 ? (LONG64)n * ((rounds + 7) / 8) : (LONG64)n * rounds; char s[96]; snprintf(s, sizeof s, "%s, %d luồng đếm đúng", names[kind], n); check(shared_n == want, s);
        printf("    %.2f triệu lượt khóa mỗi giây\n", (double)n * rounds / t / 1e6);
    }
    HANDLE p[3], c[3]; double t = now();
    for (int i = 0; i < 3; i++) p[i] = go(producer, (void *)(INT_PTR)(i * 1000000)), c[i] = go(consumer, NULL);
    WaitForMultipleObjects(3, p, TRUE, INFINITE);
    for (int i = 0; i < 3; i++) { EnterCriticalSection(&cs); while (q_len == CAP) SleepConditionVariableCS(&not_full, &cs, INFINITE); queue_[(q_head + q_len++) % CAP] = -1; LeaveCriticalSection(&cs); WakeAllConditionVariable(&not_empty); }
    check(WaitForMultipleObjects(3, c, TRUE, 20000) == WAIT_OBJECT_0, "người nhận dừng hết"); t = now() - t;
    LONG64 want = 0; for (int i = 0; i < 3; i++) for (int k = 0; k < ITEMS; k++) want += i * 1000000 + k;
    check(got_n == 3 * ITEMS && got_sum == want, "ba người gửi, ba người nhận, không mất món nào"); printf("    %.2f triệu món mỗi giây\n", 3 * ITEMS / t / 1e6);
    for (int i = 0; i < 3; i++) CloseHandle(p[i]), CloseHandle(c[i]);
    for (int round = 0; round < 40; round++) { // WakeAll phải thả hết, kể cả người bị dời sang hàng chờ của khóa
        HANDLE h[8]; gate = 0; through = 0; int use_cs = round & 1;
        for (int i = 0; i < 8; i++) h[i] = go(use_cs ? wait_gate_cs : wait_gate, (void *)(INT_PTR)(round % 4 ? 1 : i & 1));
        if (round % 8 < 4) Sleep(5);
        if (use_cs) { EnterCriticalSection(&cs); gate = 1; WakeAllConditionVariable(&gate_cv); LeaveCriticalSection(&cs); } else { AcquireSRWLockExclusive(&srw); gate = 1; ReleaseSRWLockExclusive(&srw); WakeAllConditionVariable(&gate_cv); }
        DWORD r = WaitForMultipleObjects(8, h, TRUE, 10000); for (int i = 0; i < 8; i++) CloseHandle(h[i]);
        if (r || through != 8) { check(0, "WakeAll thả đủ 8 luồng"); break; }
        if (round == 39) check(1, "WakeAll thả đủ 8 luồng, 40 vòng");
    }
    EnterCriticalSection(&cs); t = now(); SetLastError(0); BOOL ok = SleepConditionVariableCS(&not_full, &cs, 30);
    check(!ok && GetLastError() == ERROR_TIMEOUT && now() - t > 0.025, "condition variable hết giờ"); LeaveCriticalSection(&cs); DeleteCriticalSection(&cs);
}

// ---- InitOnce, WaitOnAddress, SList ----
static INIT_ONCE once = INIT_ONCE_STATIC_INIT; static volatile LONG once_n;
static BOOL CALLBACK once_fn(PINIT_ONCE o, void *p, void **ctx) { (void)o; Sleep(20); InterlockedIncrement(&once_n); *ctx = p; return TRUE; }
static DWORD WINAPI use_once(void *p) { void *v = NULL; InitOnceExecuteOnce(&once, once_fn, p, &v); return v == p; }
static volatile LONG word_; static volatile char byte_;
static DWORD WINAPI addr_waiter(void *p) { LONG z = 0; (void)p; while (word_ == 0) WaitOnAddress(&word_, &z, sizeof z, INFINITE); char c = 0; while (byte_ == 0) WaitOnAddress(&byte_, &c, 1, INFINITE); return 9; }
typedef struct { SLIST_ENTRY e; LONG v; } __attribute__((aligned(16))) Item;
static SLIST_HEADER slist; static Item items[4096];
static DWORD WINAPI slist_mix(void *p) { (void)p; LONG n = 0; for (int i = 0; i < 20000; i++) { Item *a = (Item *)InterlockedPopEntrySList(&slist); if (a) { InterlockedIncrement(&a->v); n++; InterlockedPushEntrySList(&slist, &a->e); } } return n; }
static void t_misc(void) {
    HANDLE h[4]; int same = 0; LONG64 tag;
    for (int i = 0; i < 4; i++) h[i] = go(use_once, &tag);
    WaitForMultipleObjects(4, h, TRUE, 5000);
    for (int i = 0; i < 4; i++) { DWORD c; GetExitCodeThread(h[i], &c); same += c; CloseHandle(h[i]); }
    check(once_n == 1 && same == 4, "InitOnce chạy một lần, mọi luồng nhận cùng context");
    INIT_ONCE o2 = INIT_ONCE_STATIC_INIT; BOOL pend = FALSE; void *ctx = NULL;
    check(InitOnceBeginInitialize(&o2, 0, &pend, &ctx) && pend && InitOnceComplete(&o2, 0, (void *)0x1230) && InitOnceBeginInitialize(&o2, 0, &pend, &ctx) && !pend && ctx == (void *)0x1230, "InitOnceBegin/Complete");
    HANDLE w = go(addr_waiter, NULL); Sleep(20); word_ = 1; WakeByAddressSingle((void *)&word_); Sleep(20); byte_ = 1; WakeByAddressAll((void *)&byte_);
    check(WaitForSingleObject(w, 5000) == 0, "WaitOnAddress 4 byte rồi 1 byte"); CloseHandle(w);
    LONG v = word_; SetLastError(0); check(!WaitOnAddress(&word_, &v, 4, 20) && GetLastError() == ERROR_TIMEOUT, "WaitOnAddress hết giờ");
    InitializeSListHead(&slist);
    for (int i = 0; i < 4096; i++) InterlockedPushEntrySList(&slist, &items[i].e);
    check(QueryDepthSList(&slist) == 4096, "độ dài SList");
    LONG pops = 0, sum = 0; for (int i = 0; i < 4; i++) h[i] = go(slist_mix, NULL);
    WaitForMultipleObjects(4, h, TRUE, INFINITE); for (int i = 0; i < 4; i++) { DWORD c; GetExitCodeThread(h[i], &c); pops += c; CloseHandle(h[i]); }
    int n = 0; for (SLIST_ENTRY *e = InterlockedFlushSList(&slist); e; e = e->Next) n++, sum += ((Item *)e)->v;
    check(n == 4096 && sum == pops && pops == 80000 && !InterlockedPopEntrySList(&slist), "SList bốn luồng, không mất phần tử");
}

// ---- TLS và FLS ----
static DWORD tls[100], fls; static volatile LONG fls_calls, fls_sum; static __thread int native_tls = 5;
static void WINAPI fls_done(void *p) { InterlockedIncrement(&fls_calls); InterlockedAdd(&fls_sum, (LONG)(LONG_PTR)p); }
static DWORD WINAPI tls_user(void *p) {
    int ok = native_tls == 5; LONG_PTR me = (LONG_PTR)p; native_tls = (int)me;
    for (int i = 0; i < 100; i++) ok &= TlsGetValue(tls[i]) == NULL && TlsSetValue(tls[i], (void *)(me * 1000 + i));
    FlsSetValue(fls, p); Sleep(5);
    for (int i = 0; i < 100; i++) ok &= TlsGetValue(tls[i]) == (void *)(me * 1000 + i);
    return ok && native_tls == me && FlsGetValue(fls) == p;
}
static void t_tls(void) {
    int ok = 1; for (int i = 0; i < 100; i++) ok &= (tls[i] = TlsAlloc()) != TLS_OUT_OF_INDEXES;
    fls = FlsAlloc(fls_done); check(ok && fls != FLS_OUT_OF_INDEXES, "cấp 100 ô TLS, một ô FLS");
    HANDLE h[4]; ok = 1; for (int i = 0; i < 4; i++) h[i] = go(tls_user, (void *)(LONG_PTR)(i + 1));
    WaitForMultipleObjects(4, h, TRUE, 5000); for (int i = 0; i < 4; i++) { DWORD c; GetExitCodeThread(h[i], &c); ok &= c; CloseHandle(h[i]); }
    check(ok, "TLS riêng từng luồng, kể cả ô mở rộng"); check(fls_calls == 4 && fls_sum == 10, "FLS gọi lại khi luồng thoát");
    TlsSetValue(tls[3], (void *)1); TlsSetValue(tls[90], (void *)1); TlsFree(tls[3]); TlsFree(tls[90]);
    DWORD a = TlsAlloc(), b = TlsAlloc(); check(!TlsGetValue(a) && !TlsGetValue(b) && GetLastError() == 0, "ô TLS cấp lại phải sạch");
    TlsFree(a); TlsFree(b); for (int i = 0; i < 100; i++) if (i != 3 && i != 90) TlsFree(tls[i]);
    FlsFree(fls); check(!TlsSetValue(5000, NULL), "chỉ số TLS sai");
}

// ---- thứ tự ghi nhớ kiểu x86: ghi dữ liệu rồi ghi cờ, đều là lệnh ghi thường ----
static volatile LONG data_[1024], flag_, bad_order, ack_;
static DWORD WINAPI litmus_reader(void *p) {
    (void)p;
    for (LONG i = 1; i <= 100000; i++) {
        while (flag_ != i) YieldProcessor();
        if (data_[(i * 64) & 1023] != i) InterlockedIncrement(&bad_order);
        ack_ = i;
    }
    return 0;
}
static void t_order(void) {
    HANDLE h = go(litmus_reader, NULL);
    for (LONG i = 1; i <= 100000; i++) { data_[(i * 64) & 1023] = i; flag_ = i; while (ack_ != i) YieldProcessor(); }
    join(h); check(bad_order == 0, "ghi dữ liệu rồi ghi cờ: người đọc thấy đúng thứ tự");
}

// ---- pool luồng ----
static volatile LONG blocked; static HANDLE pool_done;
static DWORD WINAPI pool_item(void *p) { if (InterlockedDecrement((LONG *)p) == 0) SetEvent(pool_done); return 0; }
static void CALLBACK pool_work(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WORK w) { (void)i; (void)w; InterlockedIncrement((LONG *)ctx); }
static void CALLBACK pool_timer(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_TIMER t) { (void)i; (void)t; InterlockedIncrement((LONG *)ctx); }
static void CALLBACK pool_wait(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WAIT w, TP_WAIT_RESULT r) { (void)w; if (r == WAIT_OBJECT_0) SetEventWhenCallbackReturns(i, ctx); }
static void CALLBACK reg_wait(void *ctx, BOOLEAN timed) { InterlockedAdd((LONG *)ctx, timed ? 100 : 1); }
static void CALLBACK block_on(PTP_CALLBACK_INSTANCE i, void *ctx) { (void)i; WaitForSingleObject(ctx, 5000); InterlockedDecrement(&blocked); }
static void t_pool(void) {
    pool_done = CreateEventA(NULL, FALSE, FALSE, NULL); LONG left = 1000, hits = 0, ticks = 0, waits = 0;
    for (int i = 0; i < 1000; i++) QueueUserWorkItem(pool_item, &left, WT_EXECUTEDEFAULT);
    check(WaitForSingleObject(pool_done, 10000) == 0 && left == 0, "QueueUserWorkItem 1000 việc");
    PTP_WORK w = CreateThreadpoolWork(pool_work, &hits, NULL); for (int i = 0; i < 500; i++) SubmitThreadpoolWork(w);
    WaitForThreadpoolWorkCallbacks(w, FALSE); check(hits == 500, "threadpool work"); CloseThreadpoolWork(w);
    PTP_TIMER t = CreateThreadpoolTimer(pool_timer, &ticks, NULL); FILETIME ft; ULARGE_INTEGER d; d.QuadPart = (ULONGLONG)-100000LL; ft.dwLowDateTime = d.LowPart; ft.dwHighDateTime = d.HighPart;
    ULONGLONG t0 = GetTickCount64(); SetThreadpoolTimer(t, &ft, 10, 0); Sleep(100); SetThreadpoolTimer(t, NULL, 0, 0); WaitForThreadpoolTimerCallbacks(t, TRUE); LONG seen = ticks, most = (LONG)((GetTickCount64() - t0) / 10) + 2; Sleep(40); // máy bận thì Sleep(100) dài hơn, nên trần tính theo giờ thật
    check(seen >= 4 && seen <= most && ticks == seen, "threadpool timer lặp rồi dừng"); CloseThreadpoolTimer(t);
    HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL); PTP_WAIT pw = CreateThreadpoolWait(pool_wait, pool_done, NULL); SetThreadpoolWait(pw, e, NULL); SetEvent(e);
    check(WaitForSingleObject(pool_done, 5000) == 0, "threadpool wait"); WaitForThreadpoolWaitCallbacks(pw, FALSE); CloseThreadpoolWait(pw);
    HANDLE rw; RegisterWaitForSingleObject(&rw, e, reg_wait, &waits, 30, WT_EXECUTEONLYONCE); Sleep(100); UnregisterWaitEx(rw, INVALID_HANDLE_VALUE); check(waits == 100, "RegisterWait hết giờ");
    blocked = 40; HANDLE g = CreateEventA(NULL, TRUE, FALSE, NULL); // 39 việc đứng chờ: pool phải tự nở để việc cuối vẫn chạy
    for (int i = 0; i < 39; i++) TrySubmitThreadpoolCallback(block_on, g, NULL);
    left = 1; QueueUserWorkItem(pool_item, &left, 0); check(WaitForSingleObject(pool_done, 4000) == 0, "pool nở ra khi mọi luồng đang kẹt"); SetEvent(g);
    for (int i = 0; i < 200 && blocked > 1; i++) Sleep(10);
    check(blocked == 1, "việc kẹt được thả"); CloseHandle(g); CloseHandle(e); CloseHandle(pool_done);
}

// ---- fiber ----
static void *main_fiber; static int fiber_trace;
static void CALLBACK fiber_fn(void *p) { for (;;) { fiber_trace = fiber_trace * 10 + (int)(INT_PTR)p; SwitchToFiber(main_fiber); } }
static void t_fibers(void) {
    main_fiber = ConvertThreadToFiber(NULL); if (!main_fiber) { check(0, "ConvertThreadToFiber"); return; }
    void *a = CreateFiber(0, fiber_fn, (void *)1), *b = CreateFiber(0, fiber_fn, (void *)2); volatile double keep = 1.5;
    for (int i = 0; i < 3; i++) { SwitchToFiber(a); SwitchToFiber(b); }
    check(fiber_trace == 121212 && keep == 1.5, "đổi qua lại giữa ba fiber"); DeleteFiber(a); DeleteFiber(b); ConvertFiberToThread();
}

// ---- giết luồng ở mọi tư thế ----
static volatile LONG spinning; static HANDLE dead_mutex;
static DWORD WINAPI spin_forever(void *p) { (void)p; spinning = 1; for (;;) spinning++; }
static DWORD WINAPI sleep_forever(void *p) { if (p) WaitForSingleObject(p, INFINITE); else Sleep(INFINITE); return 5; }
static DWORD WINAPI hold_and_wait(void *p) { WaitForSingleObject(dead_mutex, INFINITE); InterlockedIncrement((LONG *)p); Sleep(INFINITE); return 0; }
static DWORD WINAPI wait_word(void *p) { LONG z = 0; InterlockedIncrement((LONG *)p); static LONG w; WaitOnAddress(&w, &z, 4, INFINITE); return 5; }
static CRITICAL_SECTION kill_cs; static SRWLOCK kill_srw = SRWLOCK_INIT; static CONDITION_VARIABLE kill_cv = CONDITION_VARIABLE_INIT; static volatile LONG kill_in;
static DWORD WINAPI wait_lock(void *p) {
    InterlockedIncrement(&kill_in);
    if (p == (void *)1) EnterCriticalSection(&kill_cs);
    else if (p == (void *)2) AcquireSRWLockExclusive(&kill_srw);
    else if (p == (void *)3) AcquireSRWLockShared(&kill_srw);
    else { EnterCriticalSection(&kill_cs); SleepConditionVariableCS(&kill_cv, &kill_cs, INFINITE); }
    InterlockedIncrement(&kill_in); return 5;
}
static DWORD WINAPI take_locks(void *p) { EnterCriticalSection(&kill_cs); LeaveCriticalSection(&kill_cs); AcquireSRWLockExclusive(&kill_srw); ReleaseSRWLockExclusive(&kill_srw); AcquireSRWLockShared(&kill_srw); ReleaseSRWLockShared(&kill_srw); return (DWORD)(INT_PTR)p; }
static int kill_it(HANDLE h) { DWORD c = 0; Sleep(20); BOOL ok = TerminateThread(h, 66); ok &= WaitForSingleObject(h, 3000) == 0 && GetExitCodeThread(h, &c) && c == 66; CloseHandle(h); return ok; }
static int reach(volatile LONG *v, LONG want, const char *what) { for (int i = 0; i < 10000; i++) { if (*v >= want) return 1; Sleep(1); } printf("SAI chờ quá lâu: %s, mới %ld/%ld\n", what, *v, want); fflush(stdout); return 0; }
static void t_kill(void) {
    LONG n = 0; HANDLE word, e = CreateEventA(NULL, TRUE, FALSE, NULL);
    check(kill_it(go(spin_forever, NULL)), "TerminateThread khi đang quay vòng"); LONG a = spinning; Sleep(20); check(a == spinning, "luồng bị giết thì dừng hẳn");
    check(kill_it(go(sleep_forever, e)) && kill_it(go(sleep_forever, NULL)) && (word = go(wait_word, &n)) && reach(&n, 1, "WaitOnAddress") && kill_it(word), "TerminateThread khi đang chờ, đang ngủ, đang WaitOnAddress");
    dead_mutex = CreateMutexA(NULL, FALSE, NULL); HANDLE h = go(hold_and_wait, &n); if (!reach(&n, 2, "mutex")) { fails++; return; }
    check(kill_it(h) && WaitForSingleObject(dead_mutex, 3000) == WAIT_ABANDONED, "mutex của luồng bị giết thành bỏ rơi"); ReleaseMutex(dead_mutex); CloseHandle(dead_mutex);
    h = CreateThread(NULL, 0, ret_plus, NULL, CREATE_SUSPENDED, NULL); check(kill_it(h), "TerminateThread khi còn treo"); CloseHandle(e);
    InitializeCriticalSection(&kill_cs); EnterCriticalSection(&kill_cs); AcquireSRWLockExclusive(&kill_srw);
    HANDLE w[4], later = go(take_locks, (void *)9); for (int i = 0; i < 3; i++) w[i] = go(wait_lock, (void *)(INT_PTR)(i + 1));
    if (!reach(&kill_in, 3, "ba luồng vào khóa")) { fails++; return; }
    DWORD t0 = GetTickCount(); int dead = kill_it(w[0]) & kill_it(w[1]) & kill_it(w[2]); check(dead && kill_in == 3, "TerminateThread khi đang ngủ ở critical section và SRW");
    printf("    ba lần giết: %lu ms\n", GetTickCount() - t0);
    LeaveCriticalSection(&kill_cs); ReleaseSRWLockExclusive(&kill_srw);
    DWORD got = 0; check(WaitForSingleObject(later, 3000) == 0 && GetExitCodeThread(later, &got) && got == 9, "người còn lại vẫn lấy được khóa"); CloseHandle(later);
    w[3] = go(wait_lock, (void *)4); if (!reach(&kill_in, 4, "biến điều kiện")) { fails++; return; }
    dead = kill_it(w[3]); check(dead && TryEnterCriticalSection(&kill_cs), "giết luồng đang SleepConditionVariableCS không để khóa bị kẹt"); LeaveCriticalSection(&kill_cs);
}

// ---- pool: pool riêng có trần, nhiều lượt chờ, nhiều hẹn giờ ----
static volatile LONG in_now, in_max, seq_bad, seq_next, order_n, order_bad; static CRITICAL_SECTION order_cs;
static void CALLBACK one_by_one(PTP_CALLBACK_INSTANCE i, void *ctx) { (void)i; LONG k = InterlockedIncrement(&in_now); if (k > in_max) in_max = k; if ((LONG)(INT_PTR)ctx != seq_next) seq_bad++; seq_next++; if ((INT_PTR)ctx % 16 == 0) Sleep(1); InterlockedDecrement(&in_now); }
static void CALLBACK count_wait(void *ctx, BOOLEAN timed) { InterlockedExchangeAdd((LONG *)ctx, timed ? 1000000 : 1); }
static void CALLBACK timed_in_order(void *ctx, BOOLEAN x) { (void)x; EnterCriticalSection(&order_cs); if (now() * 1e3 < *(double *)ctx - 0.5) order_bad++; order_n++; LeaveCriticalSection(&order_cs); }
static SYNCHRONIZATION_BARRIER barrier; static volatile LONG bar_last, bar_bad, bar_at[4];
static DWORD WINAPI bar_user(void *p) { int me = (int)(INT_PTR)p; for (int i = 0; i < 300; i++) { bar_at[me] = i; if (EnterSynchronizationBarrier(&barrier, 0)) InterlockedIncrement(&bar_last); for (int k = 0; k < 4; k++) if (bar_at[k] < i) InterlockedIncrement(&bar_bad); } return 0; }
typedef LONG (WINAPI *AlertFn)(ULONG_PTR); typedef LONG (WINAPI *AlertWaitFn)(void *, LARGE_INTEGER *); static AlertWaitFn alert_wait_fn;
static DWORD WINAPI alerted(void *p) { return (DWORD)alert_wait_fn(p, NULL); }
static volatile LONG ctrl_seen; static BOOL WINAPI on_ctrl(DWORD ev) { ctrl_seen = 10 + (LONG)ev; return TRUE; }
static void CALLBACK detach_work(PTP_CALLBACK_INSTANCE in, void *ctx, PTP_WORK work) {
    (void)work;
    HANDLE *events = ctx;
    SetEventWhenCallbackReturns(in, events[1]);
    DisassociateCurrentThreadFromCallback(in);
    WaitForSingleObject(events[0], 5000);
}
static void t_pool2(void) {
    PTP_POOL pool = CreateThreadpool(NULL); TP_CALLBACK_ENVIRON env; InitializeThreadpoolEnvironment(&env); SetThreadpoolCallbackPool(&env, pool); SetThreadpoolThreadMaximum(pool, 1); SetThreadpoolThreadMinimum(pool, 1);
    for (int i = 0; i < 400; i++) TrySubmitThreadpoolCallback(one_by_one, (void *)(INT_PTR)i, &env);
    for (int i = 0; i < 3000 && seq_next < 400; i++) Sleep(1);
    check(seq_next == 400 && in_max == 1 && !seq_bad, "pool riêng trần 1: chạy lần lượt, đúng thứ tự"); HANDLE gates[2] = { CreateEventW(NULL, TRUE, FALSE, NULL), CreateEventW(NULL, TRUE, FALSE, NULL) };
    PTP_WORK detached = CreateThreadpoolWork(detach_work, gates, &env);
    SubmitThreadpoolWork(detached);
    WaitForThreadpoolWorkCallbacks(detached, FALSE);
    check(WaitForSingleObject(gates[1], 0) == WAIT_TIMEOUT, "DisassociateCurrentThreadFromCallback nhả chờ trước khi trả về");
    CloseThreadpoolWork(detached);
    CloseThreadpool(pool);
    SetEvent(gates[0]);
    check(WaitForSingleObject(gates[1], 5000) == WAIT_OBJECT_0, "CloseThreadpool giữ callback đang chạy");
    CloseHandle(gates[0]); CloseHandle(gates[1]);
    static HANDLE ev[300], wt[300]; static LONG hits[300]; int ok = 1; LONG many = 0;
    for (int i = 0; i < 300; i++) { ev[i] = CreateEventA(NULL, FALSE, FALSE, NULL); ok &= RegisterWaitForSingleObject(&wt[i], ev[i], count_wait, &hits[i], i % 3 == 2 ? 60 : INFINITE, i % 3 ? WT_EXECUTEONLYONCE : 0); }
    for (int r = 0; r < 3; r++) { for (int i = 0; i < 300; i++) if (i % 3 != 2) SetEvent(ev[i]); Sleep(30); } Sleep(60);
    for (int i = 0; i < 300; i++) { ok &= UnregisterWaitEx(wt[i], INVALID_HANDLE_VALUE); CloseHandle(ev[i]); many += hits[i] != (i % 3 == 0 ? 3 : i % 3 == 1 ? 1 : 1000000); }
    check(ok && !many, "300 lượt RegisterWait: lặp, một lần, hết giờ"); if (many) printf("    sai %ld lượt\n", many);
    InitializeCriticalSection(&order_cs); HANDLE q = CreateTimerQueue(), t; static double due[2000]; double base = now() * 1e3;
    for (int i = 0; i < 2000; i++) { DWORD d = (DWORD)(i * 7919 % 150); due[i] = base + d; CreateTimerQueueTimer(&t, q, timed_in_order, &due[i], d, 0, WT_EXECUTEDEFAULT); }
    for (int i = 0; i < 400 && order_n < 2000; i++) Sleep(5);
    check(order_n == 2000 && !order_bad, "2000 hẹn giờ, không cái nào nổ sớm"); DeleteTimerQueueEx(q, INVALID_HANDLE_VALUE);
    HANDLE h[4]; InitializeSynchronizationBarrier(&barrier, 4, -1); for (int i = 0; i < 4; i++) h[i] = go(bar_user, (void *)(INT_PTR)i); WaitForMultipleObjects(4, h, TRUE, 20000); for (int i = 0; i < 4; i++) CloseHandle(h[i]);
    check(bar_last == 300 && !bar_bad, "rào chắn bốn luồng, 300 vòng"); DeleteSynchronizationBarrier(&barrier);
    AlertFn alert = (AlertFn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtAlertThreadByThreadId"); alert_wait_fn = (AlertWaitFn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtWaitForAlertByThreadId");
    if (alert && alert_wait_fn) { DWORD id, c = 0; h[0] = CreateThread(NULL, 0, alerted, &id, 0, &id); Sleep(10); alert(id); WaitForSingleObject(h[0], 5000); GetExitCodeThread(h[0], &c); CloseHandle(h[0]); LARGE_INTEGER d; d.QuadPart = -100000; check(c == 0x101 && alert_wait_fn(NULL, &d) == 0x102, "NtAlertThreadByThreadId"); }
    if (SetConsoleCtrlHandler(on_ctrl, TRUE) && GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, 0)) { for (int i = 0; i < 200 && !ctrl_seen; i++) Sleep(5); check(ctrl_seen == 11, "SetConsoleCtrlHandler được gọi"); SetConsoleCtrlHandler(on_ctrl, FALSE); } else printf("    chưa có Ctrl+C, bỏ qua\n");
}

// ---- độ trễ: không chấm điểm, chỉ in số ----
static SRWLOCK pp_srw; static CONDITION_VARIABLE pp_cv; static volatile int pp_turn;
static DWORD WINAPI pp_other(void *p) { (void)p; for (int i = 0; i < 5000; i++) { AcquireSRWLockExclusive(&pp_srw); while (pp_turn != 1) SleepConditionVariableSRW(&pp_cv, &pp_srw, INFINITE, 0); pp_turn = 0; ReleaseSRWLockExclusive(&pp_srw); WakeConditionVariable(&pp_cv); } return 0; }
static int cmp_double(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
enum { SAMPLES_SET = 2000 };
static HANDLE start_event, ack_event;
static LARGE_INTEGER posted, arrived[SAMPLES_SET];
static DWORD WINAPI receiver(void *p) {
    (void)p;
    for (int i = 0; i < SAMPLES_SET; i++) {
        if (WaitForSingleObject(start_event, 5000) != WAIT_OBJECT_0) return 1;
        QueryPerformanceCounter(&arrived[i]);
        arrived[i].QuadPart -= posted.QuadPart;
        SetEvent(ack_event);
    }
    return 0;
}
static void t_event_latency(void) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    start_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ack_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE h = start_event && ack_event ? go(receiver, NULL) : NULL;
    int n = 0;
    static double delta[SAMPLES_SET];
    if (h) {
        for (; n < SAMPLES_SET; n++) {
            QueryPerformanceCounter(&posted);
            if (!SetEvent(start_event) || WaitForSingleObject(ack_event, 5000) != WAIT_OBJECT_0) break;
            delta[n] = 1e9 * arrived[n].QuadPart / f.QuadPart;
        }
        join(h);
    }
    if (start_event) CloseHandle(start_event);
    if (ack_event) CloseHandle(ack_event);
    qsort(delta, n, sizeof *delta, cmp_double);
    check(n == SAMPLES_SET && delta[0] >= 0, "SetEvent tới luồng nhận");
    if (n) printf("SetEvent -> WaitForSingleObject n=%d p50=%.0f p95=%.0f p99=%.0f ns\n",
                  n, delta[n/2], delta[n*95/100], delta[n*99/100]);
}
static void t_latency(void) {
    HANDLE h = go(pp_other, NULL); double t = now();
    for (int i = 0; i < 5000; i++) { AcquireSRWLockExclusive(&pp_srw); pp_turn = 1; ReleaseSRWLockExclusive(&pp_srw); WakeConditionVariable(&pp_cv); AcquireSRWLockExclusive(&pp_srw); while (pp_turn != 0) SleepConditionVariableSRW(&pp_cv, &pp_srw, INFINITE, 0); ReleaseSRWLockExclusive(&pp_srw); }
    t = now() - t; join(h); printf("    SRW và condition variable, một lượt đi về: %.2f us\n", t / 5000 * 1e6);
    static double d[300]; for (int i = 0; i < 300; i++) { double a = now(); Sleep(1); d[i] = (now() - a) * 1e3; } qsort(d, 300, sizeof *d, cmp_double);
    printf("    Sleep(1): trung vị %.3f ms, 99%% dưới %.3f ms\n", d[150], d[296]); check(d[0] >= 0.99, "Sleep(1) không dậy sớm");
}

#ifdef _WIN64
// Dùng đúng byte lệnh để thay hằng số, không phụ thuộc cách dịch của trình biên dịch.
__attribute__((naked,noinline,aligned(4096))) static int patch_target(void) {
    __asm__ volatile(".byte 0xb8,37,0,0,0,0xc3");
}
static volatile LONG flip_stop;
static DWORD WINAPI flip_neighbor(void *p) {
    DWORD old;
    for (unsigned i = 0; !InterlockedCompareExchange(&flip_stop, 0, 0); i++) {
        DWORD prot = i % 3 == 0 ? PAGE_NOACCESS : i % 3 == 1 ? PAGE_READONLY | PAGE_GUARD : PAGE_READONLY;
        if (!VirtualProtect(p, 4096, prot, &old)) return 1;
        SwitchToThread();
    }
    return 0;
}
static void t_jit_pages(void) {
    DWORD old, dummy, exit_code = 1;
    int (*volatile run)(void) = patch_target;
    unsigned char *code = (unsigned char *)(ULONG_PTR)run;
    check(run() == 37, "đọc mã gốc PE");
    for (int i = 0; i < 2; i++) {
        if (!VirtualProtect(code, 6, PAGE_EXECUTE_READWRITE, &old)) { check(0, "mở trang mã"); return; }
        code[1] = i ? 37 : 91;
        check(VirtualProtect(code, 6, old, &dummy) && FlushInstructionCache(GetCurrentProcess(), code, 6)
            && run() == (i ? 37 : 91), "đổi mã PE rồi phục hồi quyền");
    }
    unsigned char *mem = VirtualAlloc(NULL, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!mem) { check(0, "cấp trang mã"); return; }
    unsigned char *end = mem + 4095;
    *end = 0xc3;
    MEMORY_BASIC_INFORMATION info;
    for (int k = 0; k < 2; k++) {
        DWORD prot = k ? PAGE_NOACCESS : PAGE_READONLY | PAGE_GUARD;
        if (!VirtualProtect(mem + 4096, 4096, prot, &old)) { check(0, "đặt quyền trang kề"); break; }
        FlushInstructionCache(GetCurrentProcess(), end, 1);
        ((void (*)(void))(ULONG_PTR)end)();
        check(VirtualQuery(mem + 4096, &info, sizeof info) && info.Protect == prot, "dò không làm mất guard");
    }
    HANDLE h = go(flip_neighbor, mem + 4096);
    int ok = h != NULL;
    for (int i = 0; ok && i < 256; i++) {
        unsigned char *q = mem + 4090;
        q[0] = 0xb8; q[1] = (unsigned char)i; q[2] = q[3] = q[4] = 0; q[5] = 0xc3;
        run = (int (*)(void))(ULONG_PTR)q;
        ok = FlushInstructionCache(GetCurrentProcess(), q, 6) && run() == i;
    }
    InterlockedExchange(&flip_stop, 1);
    if (h) { WaitForSingleObject(h, INFINITE); GetExitCodeThread(h, &exit_code); CloseHandle(h); }
    check(ok && !exit_code, "dịch sát trang đổi quyền đồng thời");
    VirtualFree(mem, 0, MEM_RELEASE);
}
#endif

int main(int argc, char **argv) {
#ifdef _WIN64
    if (argc == 2 && !strcmp(argv[1], "jit_pages")) { puts("jit_pages"); t_jit_pages(); return (int)fails; }
#endif
    static const struct { const char *name; void (*fn)(void); } all[] = { { "threads", t_threads }, { "objects", t_objects }, { "timers", t_timers }, { "locks", t_locks }, { "cs_order", t_cs_order }, { "cs_heavy", t_cs_heavy }, { "misc", t_misc }, { "tls", t_tls }, { "order", t_order }, { "pool", t_pool }, { "fibers", t_fibers }, { "kill", t_kill }, { "pool2", t_pool2 }, { "latency", t_latency }, { "event_latency", t_event_latency } };
    for (int i = 0; i < (int)(sizeof all / sizeof *all); i++) if (argc < 2 || !strcmp(argv[1], all[i].name)) { printf("[%s]\n", all[i].name); all[i].fn(); }
    printf("%ld đúng, %ld sai\n", passed, fails);
    return (int)fails;
}
