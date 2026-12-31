// Luồng: dừng, chạy tiếp, ngữ cảnh, mã thoát, ưu tiên, ghim nhân, tên, quyền, ngăn xếp, TLS.
#include "../probe.h"
#include <process.h>

static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static DWORD join(HANDLE h) { DWORD c = 0xDEAD; if (!h) return c; if (WaitForSingleObject(h, 5000) == WAIT_OBJECT_0) GetExitCodeThread(h, &c); CloseHandle(h); return c; }
static DWORD run(LPTHREAD_START_ROUTINE f, void *p) { return join(go(f, p)); }

static volatile LONG stop, ticks, landed;
static DWORD WINAPI give(void *p) { return (DWORD)(ULONG_PTR)p; }
static DWORD WINAPI spin(void *p) { (void)p; while (!stop) ticks++; return 5; }
static DWORD WINAPI wait_long(void *p) { return WaitForSingleObject((HANDLE)p, 8000); }
static DWORD WINAPI sleeper(void *p) { (void)p; for (int i = 0; i < 80 && !stop; i++) { Sleep(50); ticks++; } return 6; }

// ---- mã thoát ----
static DWORD WINAPI exit_mid(void *p) { ExitThread((DWORD)(ULONG_PTR)p); return 0; }
static unsigned __stdcall crt_thread(void *p) { if (p) _endthreadex(33); return 34; }
static void exits(void) {
    static const DWORD codes[] = { 0, 1, 259, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF }; char k[64]; DWORD c = 1, id = 0; HANDLE h;
    for (int i = 0; i < 6; i++) { sprintf(k, "return %lx", codes[i]); P_NUM(k, run(give, (void *)(ULONG_PTR)codes[i])); sprintf(k, "ExitThread %lx", codes[i]); P_NUM(k, run(exit_mid, (void *)(ULONG_PTR)codes[i])); }
    h = (HANDLE)_beginthreadex(NULL, 0, crt_thread, NULL, 0, NULL); P_NUM("_beginthreadex", join(h)); h = (HANDLE)_beginthreadex(NULL, 0, crt_thread, &c, 0, NULL); P_NUM("_endthreadex", join(h));
    HANDLE e = CreateEventW(NULL, TRUE, FALSE, NULL); h = CreateThread(NULL, 0, wait_long, e, 0, &id); P_VAL("exit code while running", GetExitCodeThread(h, &c)); P_NUM("code while running", c); P_NUM("id multiple of 4", id && id % 4 == 0); P_NUM("GetThreadId", GetThreadId(h) == id); P_NUM("GetProcessIdOfThread", GetProcessIdOfThread(h) == GetCurrentProcessId());
    P_VAL("TerminateThread(waiting)", TerminateThread(h, 77)); P_VAL("wait terminated", WaitForSingleObject(h, 3000)); GetExitCodeThread(h, &c); P_NUM("terminated code", c); P_VAL("TerminateThread(finished)", TerminateThread(h, 78)); GetExitCodeThread(h, &c); P_NUM("code unchanged", c);
    P_VAL("SuspendThread(finished)", SuspendThread(h)); P_VAL("ResumeThread(finished)", ResumeThread(h)); P_VAL("SetThreadPriority(finished)", SetThreadPriority(h, THREAD_PRIORITY_NORMAL)); P_VAL("GetThreadPriority(finished)", GetThreadPriority(h)); HANDLE o; P_OK("OpenThread(finished, handle open)", o = OpenThread(SYNCHRONIZE, FALSE, id)); if (o) CloseHandle(o); CloseHandle(h);
    stop = 0; h = go(spin, NULL); Sleep(30); P_VAL("TerminateThread(spinning)", TerminateThread(h, 79)); P_NUM("spinning code", join(h));
    h = CreateThread(NULL, 0, give, NULL, CREATE_SUSPENDED, NULL); P_VAL("TerminateThread(never ran)", TerminateThread(h, 80)); P_NUM("never ran code", join(h));
    HANDLE m = CreateMutexW(NULL, FALSE, NULL); h = go(wait_long, m); Sleep(50); P_NUM("mutex taker", join(h)); P_VAL("abandoned by exit", WaitForSingleObject(m, 0)); ReleaseMutex(m); CloseHandle(m);
    P_VAL("OpenThread(0)", OpenThread(SYNCHRONIZE, FALSE, 0) != NULL); P_VAL("OpenThread(unknown)", OpenThread(SYNCHRONIZE, FALSE, 0x7FFFFFF0) != NULL); P_VAL("TerminateThread(NULL)", TerminateThread(NULL, 0)); P_VAL("GetExitCodeThread(event)", GetExitCodeThread(e, &c)); P_VAL("GetThreadId(event)", GetThreadId(e)); CloseHandle(e);
    P_OK("CreateThread(flags 1)", h = CreateThread(NULL, 0, give, (void *)3, 1, NULL)); if (h) join(h); P_OK("CreateThread(stack too big)", h = CreateThread(NULL, ~(SIZE_T)0 >> 1, give, (void *)3, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL)); if (h) join(h);
    HANDLE me = OpenProcess(PROCESS_ALL_ACCESS, FALSE, GetCurrentProcessId()); P_OK("CreateRemoteThread(own real handle)", h = CreateRemoteThread(me, NULL, 0, give, (void *)21, 0, NULL)); if (h) P_NUM("remote thread code", join(h)); if (me) CloseHandle(me);
    P_NUM("GetCurrentThread", (LONG_PTR)GetCurrentThread()); P_NUM("GetCurrentProcess", (LONG_PTR)GetCurrentProcess());
}

// ---- dừng và chạy tiếp ----
static void suspends(void) {
    HANDLE h = CreateThread(NULL, 0, give, (void *)4, CREATE_SUSPENDED, NULL);
    P_VAL("wait suspended", WaitForSingleObject(h, 60)); P_VAL("suspend again", SuspendThread(h)); P_VAL("resume", ResumeThread(h)); P_VAL("wait still suspended", WaitForSingleObject(h, 60)); P_VAL("resume last", ResumeThread(h)); P_NUM("ran", join(h));
    stop = 0; ticks = 0; h = go(spin, NULL); for (int i = 0; i < 3000 && !ticks; i++) Sleep(1); P_VAL("suspend spinning", SuspendThread(h)); CONTEXT c; memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_CONTROL; P_VAL("GetThreadContext(spinning)", GetThreadContext(h, &c)); LONG a = ticks; Sleep(60); P_NUM("really stopped", a == ticks); P_VAL("resume spinning", ResumeThread(h)); P_VAL("resume not suspended", ResumeThread(h)); Sleep(60); P_NUM("moves again", a != ticks);
    int n = 0; DWORD r = 0, e = 0; while (n < 200) { SetLastError(0); r = SuspendThread(h); if (r == (DWORD)-1) { e = GetLastError(); break; } n++; } P_NUM("deepest suspend", n); P_NUM("suspend limit error", e); while (n-- > 0) ResumeThread(h); stop = 1; P_NUM("spin result", join(h));
    HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL); h = go(wait_long, ev); Sleep(60); P_VAL("suspend waiting", SuspendThread(h)); SetEvent(ev); P_VAL("suspended waiter does not finish", WaitForSingleObject(h, 100)); P_VAL("resume waiting", ResumeThread(h)); P_NUM("waiter result", join(h)); P_VAL("event was consumed", WaitForSingleObject(ev, 0)); CloseHandle(ev);
    P_VAL("SuspendThread(NULL)", SuspendThread(NULL)); P_VAL("ResumeThread(NULL)", ResumeThread(NULL));
}

// ---- ngữ cảnh ----
static DWORD WINAPI land(void *p) { landed = 1; ExitThread(p ? 0 : 55); return 0; }
static void contexts(void) {
    CONTEXT c; HANDLE h; memset(&c, 0, sizeof c);
    h = CreateThread(NULL, 0, give, (void *)0x1234, CREATE_SUSPENDED, NULL); c.ContextFlags = CONTEXT_FULL; P_VAL("get, never ran", GetThreadContext(h, &c));
#ifdef _WIN64
    P_NUM("rcx is start", c.Rcx == (DWORD64)(ULONG_PTR)give); P_NUM("rdx is parameter", c.Rdx == 0x1234); P_NUM("rip set", c.Rip != 0); P_NUM("rip is not start", c.Rip != (DWORD64)(ULONG_PTR)give); P_NUM("rsp mod 16", c.Rsp & 15); P_NUM("cs", c.SegCs); P_NUM("ss", c.SegSs);
    c.Rdx = 0x4321;
#else
    P_NUM("eax is start", c.Eax == (DWORD)(ULONG_PTR)give); P_NUM("ebx is parameter", c.Ebx == 0x1234); P_NUM("eip set", c.Eip != 0); P_NUM("eip is not start", c.Eip != (DWORD)(ULONG_PTR)give); P_NUM("cs", c.SegCs); P_NUM("ss", c.SegSs);
    c.Ebx = 0x4321;
#endif
    P_VAL("set parameter", SetThreadContext(h, &c)); ResumeThread(h); P_NUM("runs with new parameter", join(h));
    stop = 0; ticks = 0; h = go(spin, NULL); for (int i = 0; i < 3000 && !ticks; i++) Sleep(1); SuspendThread(h); memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER; P_VAL("get spinning", GetThreadContext(h, &c)); P_NUM("flags kept", (c.ContextFlags & 0xFFFFFF) == ((CONTEXT_CONTROL | CONTEXT_INTEGER) & 0xFFFFFF));
#ifdef _WIN64
    P_NUM("rip near spin", c.Rip - (DWORD64)(ULONG_PTR)spin < 4096); c.Rip = (DWORD64)(ULONG_PTR)land; c.Rsp = ((c.Rsp - 1024) & ~(DWORD64)15) - 8; c.Rcx = 0;
#else
    P_NUM("eip near spin", c.Eip - (DWORD)(ULONG_PTR)spin < 4096); c.Esp = (c.Esp - 1024) & ~15u; ((DWORD *)(ULONG_PTR)c.Esp)[0] = 0; ((DWORD *)(ULONG_PTR)c.Esp)[1] = 0; c.Eip = (DWORD)(ULONG_PTR)land;
#endif
    P_VAL("redirect", SetThreadContext(h, &c)); ResumeThread(h); if (WaitForSingleObject(h, 2000)) stop = 1; P_NUM("landed", landed); P_NUM("redirected code", join(h));
    // Thanh ghi gỡ lỗi: trình bảo vệ và móc hàm hay dùng
    stop = 0; h = go(sleeper, NULL); Sleep(30); SuspendThread(h); memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_DEBUG_REGISTERS; P_VAL("get debug registers", GetThreadContext(h, &c)); P_NUM("Dr7 clean", (c.Dr7 & 0xFF) == 0);
    c.Dr0 = (ULONG_PTR)&landed; c.Dr1 = (ULONG_PTR)&ticks; c.Dr7 = 0; c.ContextFlags = CONTEXT_DEBUG_REGISTERS; P_VAL("set debug registers", SetThreadContext(h, &c)); memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_DEBUG_REGISTERS; GetThreadContext(h, &c); P_NUM("Dr0 kept", c.Dr0 == (ULONG_PTR)&landed); P_NUM("Dr1 kept", c.Dr1 == (ULONG_PTR)&ticks); c.Dr0 = c.Dr1 = 0; SetThreadContext(h, &c);
    P_VAL("GetThreadContext(flags 0)", (c.ContextFlags = 0, GetThreadContext(h, &c))); ResumeThread(h); stop = 1; P_NUM("sleeper", join(h));
    memset(&c, 0, sizeof c); c.ContextFlags = CONTEXT_CONTROL; P_VAL("get finished", (h = go(give, NULL), WaitForSingleObject(h, 3000), SetLastError(P_UNSET), GetThreadContext(h, &c))); CloseHandle(h); P_VAL("get NULL", GetThreadContext(NULL, &c));
}

// ---- quyền trên handle luồng ----
static void rights(void) {
    static const DWORD acc[] = { SYNCHRONIZE, THREAD_QUERY_LIMITED_INFORMATION, THREAD_QUERY_INFORMATION, THREAD_SUSPEND_RESUME, THREAD_SET_INFORMATION, THREAD_GET_CONTEXT }; char k[80]; DWORD id, code; CONTEXT c; stop = 0;
    HANDLE h = CreateThread(NULL, 0, sleeper, NULL, 0, &id), o;
#define R(what, expr) do { sprintf(k, "%lx: %s", acc[i], what); P_VAL(k, expr); } while (0)
    for (int i = 0; i < 6; i++) {
        o = OpenThread(acc[i], FALSE, id); sprintf(k, "%lx: open", acc[i]); P_NUM(k, o != NULL); if (!o) continue;
        R("wait", WaitForSingleObject(o, 0)); R("exit code", GetExitCodeThread(o, &code)); R("get priority", GetThreadPriority(o)); R("set priority", SetThreadPriority(o, 0));
        R("suspend", SuspendThread(o)); R("resume", ResumeThread(o)); c.ContextFlags = CONTEXT_CONTROL; R("context", GetThreadContext(o, &c)); R("affinity", SetThreadAffinityMask(o, 1) != 0); R("times", GetThreadIOPendingFlag(o, (BOOL *)&code)); CloseHandle(o);
    }
    // Để cuối: engine nào không xét quyền thì luồng chết thật
    o = OpenThread(SYNCHRONIZE | THREAD_QUERY_INFORMATION, FALSE, id); P_VAL("terminate without right", TerminateThread(o, 1)); if (o) CloseHandle(o); P_VAL("still alive", WaitForSingleObject(h, 0));
    stop = 1; join(h);
#undef R
}

// ---- ưu tiên và nhân ----
static void priorities(void) {
    static const int lv[] = { -15, -2, -1, 0, 1, 2, 15, -16, 16, -3, 3, 6, -7, 14, 100 }; char k[64]; HANDLE me = GetCurrentThread(); BOOL b = 9; DWORD_PTR p, s, old; stop = 0;
    for (int i = 0; i < 15; i++) { sprintf(k, "set %d", lv[i]); P_VAL(k, SetThreadPriority(me, lv[i])); sprintf(k, "get after %d", lv[i]); P_NUM(k, GetThreadPriority(me)); } SetThreadPriority(me, 0);
    P_VAL("background begin", SetThreadPriority(me, THREAD_MODE_BACKGROUND_BEGIN)); P_NUM("priority in background", GetThreadPriority(me)); P_VAL("background begin twice", SetThreadPriority(me, THREAD_MODE_BACKGROUND_BEGIN)); P_VAL("background end", SetThreadPriority(me, THREAD_MODE_BACKGROUND_END)); P_VAL("background end twice", SetThreadPriority(me, THREAD_MODE_BACKGROUND_END)); P_NUM("priority after background", GetThreadPriority(me));
    HANDLE h = go(sleeper, NULL); P_VAL("background on other thread", SetThreadPriority(h, THREAD_MODE_BACKGROUND_BEGIN)); P_NUM("new thread priority", GetThreadPriority(h)); SetThreadPriority(me, 2); HANDLE g = go(sleeper, NULL); P_NUM("priority not inherited", GetThreadPriority(g)); SetThreadPriority(me, 0); stop = 1; join(h); join(g);
    P_VAL("GetThreadPriority(NULL)", GetThreadPriority(NULL)); P_VAL("get boost", GetThreadPriorityBoost(me, &b)); P_NUM("boost disabled", b); P_VAL("set boost", SetThreadPriorityBoost(me, TRUE)); GetThreadPriorityBoost(me, &b); P_NUM("boost disabled now", b); SetThreadPriorityBoost(me, FALSE);
    P_VAL("GetProcessAffinityMask", GetProcessAffinityMask(GetCurrentProcess(), &p, &s)); P_NUM("process inside system", p && (p & ~s) == 0);
    P_VAL("affinity 0", SetThreadAffinityMask(me, 0)); old = SetThreadAffinityMask(me, 1); P_NUM("old mask is process mask", old == p); P_NUM("on processor 0", GetCurrentProcessorNumber()); int off = 0; for (int i = 0; i < 200; i++) { if (i % 20 == 0) Sleep(1); off += GetCurrentProcessorNumber() != 0; } P_NUM("ever off processor 0", off > 0); P_NUM("second set returns", SetThreadAffinityMask(me, 1)); P_NUM("restore", SetThreadAffinityMask(me, p));
    if (sizeof p == 8 && !((ULONGLONG)s >> 63)) P_VAL("affinity to missing processor", SetThreadAffinityMask(me, (DWORD_PTR)((ULONGLONG)1 << 63 | 1)) != 0); else P_SKIP("affinity to missing processor"); SetThreadAffinityMask(me, p);
    GROUP_AFFINITY ga, gb; memset(&ga, 0, sizeof ga); P_VAL("GetThreadGroupAffinity", GetThreadGroupAffinity(me, &gb)); P_NUM("group", gb.Group); P_NUM("group mask", gb.Mask == p); ga.Mask = 1; ga.Group = 77; P_VAL("group 77", SetThreadGroupAffinity(me, &ga, NULL)); ga.Group = 0; P_VAL("group 0", SetThreadGroupAffinity(me, &ga, &gb)); P_NUM("previous mask", gb.Mask == p); SetThreadAffinityMask(me, p);
    P_VAL("ideal processor query", SetThreadIdealProcessor(me, MAXIMUM_PROCESSORS) < MAXIMUM_PROCESSORS); P_VAL("ideal processor 0", SetThreadIdealProcessor(me, 0) < MAXIMUM_PROCESSORS); P_VAL("ideal processor query 2", SetThreadIdealProcessor(me, MAXIMUM_PROCESSORS)); P_VAL("ideal processor 1000", SetThreadIdealProcessor(me, 1000));
}

// ---- tên, thông tin, thời gian ----
typedef HRESULT (WINAPI *SetDesc)(HANDLE, PCWSTR); typedef HRESULT (WINAPI *GetDesc)(HANDLE, PWSTR *);
static void info(void) {
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll"); SetDesc sd = (SetDesc)GetProcAddress(k32, "SetThreadDescription"); GetDesc gd = (GetDesc)GetProcAddress(k32, "GetThreadDescription"); wchar_t *s = NULL; HANDLE me = GetCurrentThread(), h; stop = 0; h = go(sleeper, NULL);
    if (sd && gd) {
        P_HR("name unset", gd(h, &s)); P_WSTR("unset name", s); LocalFree(s); s = NULL; P_HR("set name", sd(h, L"Job Worker 1")); P_HR("get name", gd(h, &s)); P_WSTR("name", s); LocalFree(s); s = NULL; P_HR("set empty", sd(h, L"")); gd(h, &s); P_WSTR("empty name", s); LocalFree(s); s = NULL;
        P_HR("set NULL", sd(h, NULL)); P_HR("set on NULL handle", sd(NULL, L"x")); P_HR("set unicode", sd(me, L"lu\x1ED3ng \x4E16")); gd(me, &s); P_WSTR("unicode name", s); LocalFree(s); s = NULL; HANDLE o = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId()); P_HR("set without right", sd(o, L"x")); P_HR("get with limited right", gd(o, &s)); LocalFree(s); CloseHandle(o);
        wchar_t *big = (wchar_t *)calloc(33000, 2); if (big) { for (int i = 0; i < 32900; i++) big[i] = L'a'; P_HR("set 32900 chars", sd(me, big)); s = NULL; gd(me, &s); P_NUM("long name length", s ? (int)wcslen(s) : -1); LocalFree(s); free(big); }
    } else P_SKIP("thread description");
    FILETIME c, e, k, u; P_VAL("GetThreadTimes(running)", GetThreadTimes(me, &c, &e, &k, &u)); P_NUM("created set", c.dwHighDateTime != 0); stop = 1; WaitForSingleObject(h, 3000); GetThreadTimes(h, &c, &e, &k, &u); P_NUM("exit after create", CompareFileTime(&e, &c) >= 0); CloseHandle(h);
    ULONGLONG cy = 0, cy2 = 0; P_VAL("QueryThreadCycleTime", QueryThreadCycleTime(me, &cy)); for (volatile int i = 0; i < 100000; i++) ; QueryThreadCycleTime(me, &cy2); P_NUM("cycles grow", cy2 > cy);
    MEMORY_PRIORITY_INFORMATION mp; P_VAL("get memory priority", GetThreadInformation(me, ThreadMemoryPriority, &mp, sizeof mp)); P_NUM("memory priority", mp.MemoryPriority); for (ULONG v = 0; v < 7; v++) { char n[40]; mp.MemoryPriority = v; sprintf(n, "set memory priority %lu", v); P_VAL(n, SetThreadInformation(me, ThreadMemoryPriority, &mp, sizeof mp)); } mp.MemoryPriority = 5; SetThreadInformation(me, ThreadMemoryPriority, &mp, sizeof mp);
    BOOL io = 7; P_VAL("GetThreadIOPendingFlag", GetThreadIOPendingFlag(me, &io)); P_NUM("io pending", io);
}

// ---- ngăn xếp ----
typedef struct { ULONG_PTR low, high; int local, committed, state, prot, below; } Stack;
static DWORD WINAPI look(void *p) { Stack *s = (Stack *)p; NT_TIB *t = (NT_TIB *)NtCurrentTeb(); MEMORY_BASIC_INFORMATION m; GetCurrentThreadStackLimits(&s->low, &s->high); s->local = (ULONG_PTR)&s > s->low && (ULONG_PTR)&s < s->high; s->committed = (ULONG_PTR)t->StackLimit > s->low; s->below = (ULONG_PTR)t->StackBase == s->high; VirtualQuery((void *)s->low, &m, sizeof m); s->state = (int)m.State; s->prot = (int)m.Protect; return m.AllocationBase == (void *)s->low; }
static int deep(int n) { volatile char pad[4096]; pad[0] = (char)n; return n ? deep(n - 1) + pad[0] : pad[0]; }
static DWORD WINAPI deep_thread(void *p) { return deep((int)(INT_PTR)p) != 12345; }
static void stacks(void) {
    static const struct { SIZE_T size; DWORD flags; } v[] = { { 0, 0 }, { 0x10000, 0 }, { 0x40000, STACK_SIZE_PARAM_IS_A_RESERVATION }, { 0x400000, STACK_SIZE_PARAM_IS_A_RESERVATION }, { 0x400000, 0 }, { 0x41000, STACK_SIZE_PARAM_IS_A_RESERVATION } };
    for (int i = 0; i < 6; i++) { Stack s; memset(&s, 0, sizeof s); DWORD r = join(CreateThread(NULL, v[i].size, look, &s, v[i].flags, NULL)); printf("stack %d : base ok %lu, size %llx, local inside %d, partly committed %d, top is TIB base %d, bottom state %x protect %x\n", i, r, (unsigned long long)(s.high - s.low), s.local, s.committed, s.below, s.state, s.prot); }
    P_NUM("3 MB deep on 4 MB stack", join(CreateThread(NULL, 0x400000, deep_thread, (void *)700, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL)));
    ULONG g = 0; P_VAL("SetThreadStackGuarantee(query)", SetThreadStackGuarantee(&g)); P_NUM("guarantee at first", g); g = 20000; P_VAL("SetThreadStackGuarantee(20000)", SetThreadStackGuarantee(&g)); g = 0; SetThreadStackGuarantee(&g); P_NUM("guarantee now", g);
}

// ---- TLS ----
static __declspec(thread) int tls_var = 1234; static DWORD slot; static HANDLE tls_go, tls_did;
static DWORD WINAPI tls_other(void *p) { (void)p; int was = TlsGetValue(slot) == NULL && tls_var == 1234; TlsSetValue(slot, (void *)7); tls_var = 9; SetEvent(tls_did); WaitForSingleObject(tls_go, 4000); return was | (TlsGetValue(slot) == NULL) << 1; }
static void tls(void) {
    static DWORD all[1200]; int n = 0; DWORD e; tls_go = CreateEventW(NULL, FALSE, FALSE, NULL); tls_did = CreateEventW(NULL, FALSE, FALSE, NULL);
    slot = TlsAlloc(); P_NUM("alloc works", slot != TLS_OUT_OF_INDEXES); P_VAL("fresh value", TlsGetValue(slot) != NULL); TlsSetValue(slot, (void *)5); tls_var = 8; HANDLE h = go(tls_other, NULL); WaitForSingleObject(tls_did, 4000); P_NUM("own value kept", (ULONG_PTR)TlsGetValue(slot)); P_NUM("own variable kept", tls_var);
    P_VAL("free", TlsFree(slot)); DWORD again = TlsAlloc(); P_NUM("slot reused", again == slot); P_NUM("reused slot is zero", (ULONG_PTR)TlsGetValue(again)); SetEvent(tls_go); P_NUM("other thread: fresh, then zero after reuse", join(h)); TlsFree(again); P_VAL("free twice", TlsFree(again));
    P_VAL("get 1088", TlsGetValue(1088) != NULL); P_VAL("set 1088", TlsSetValue(1088, NULL)); P_VAL("free 1088", TlsFree(1088)); P_VAL("get 63", TlsGetValue(63) != NULL); P_VAL("set free slot 1080", TlsSetValue(1080, (void *)1)); TlsSetValue(1080, NULL);
    while (n < 1200 && (all[n] = TlsAlloc()) != TLS_OUT_OF_INDEXES) n++; e = GetLastError(); P_NUM("last index", n ? all[n - 1] : 0); P_NUM("error when full", e); int bad = 0; for (int i = 0; i < n; i++) bad += !TlsSetValue(all[i], (void *)(ULONG_PTR)(i + 1)); for (int i = 0; i < n; i++) bad += TlsGetValue(all[i]) != (void *)(ULONG_PTR)(i + 1); P_NUM("all slots hold values", bad); for (int i = 0; i < n; i++) TlsFree(all[i]);
    CloseHandle(tls_go); CloseHandle(tls_did);
}
PROBE_MAIN({ "exits", exits }, { "suspends", suspends }, { "contexts", contexts }, { "rights", rights }, { "priorities", priorities }, { "info", info }, { "stacks", stacks }, { "tls", tls })
