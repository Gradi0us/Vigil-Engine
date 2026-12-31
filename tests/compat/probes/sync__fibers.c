// Fiber và FLS: đổi ngăn xếp, giữ thanh ghi, FLS theo fiber, callback khi xóa, đổi luồng, đổi fiber trong callback của hệ thống.
#include "../probe.h"
#include <float.h>

#ifndef FIBER_FLAG_FLOAT_SWITCH
#define FIBER_FLAG_FLOAT_SWITCH 1
#endif
static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static DWORD join(HANDLE h) { DWORD c = 0xDEAD; if (!h) return c; if (WaitForSingleObject(h, 6000) == WAIT_OBJECT_0) GetExitCodeThread(h, &c); CloseHandle(h); return c; }
static void *home, *fa, *fb; static volatile LONG steps, seen, inside; static DWORD fls, tls;

// Mỗi mục chạy trong luồng riêng: fiber hỏng không lan sang mục khác
#define ON_THREAD(name) static DWORD WINAPI name##_t(void *p); static void name(void) { P_NUM("thread ended with", join(go(name##_t, NULL))); } static DWORD WINAPI name##_t(void *p)

static void CALLBACK ping(void *p) { for (;;) { steps++; seen = seen * 3 + (LONG)(LONG_PTR)p; SwitchToFiber(p == (void *)1 ? fb : home); } }
ON_THREAD(basics) {
    (void)p; P_NUM("fiber before", IsThreadAFiber()); P_VAL("ConvertFiberToThread before", ConvertFiberToThread()); P_OK("convert", home = ConvertThreadToFiber((void *)9)); P_NUM("is fiber", IsThreadAFiber()); P_NUM("current", GetCurrentFiber() == home); P_NUM("data", (LONG_PTR)GetFiberData()); P_OK("convert twice", ConvertThreadToFiber((void *)1));
    P_OK("create a", fa = CreateFiber(0, ping, (void *)1)); P_OK("create b", fb = CreateFiberEx(0, 0x20000, 0, ping, (void *)2)); for (int i = 0; i < 1000; i++) SwitchToFiber(fa); P_NUM("steps", steps); P_NUM("back home", GetCurrentFiber() == home); P_NUM("data at home", (LONG_PTR)GetFiberData()); DeleteFiber(fa); DeleteFiber(fb);
    P_OK("CreateFiberEx(bad flags)", fa = CreateFiberEx(0, 0, 0x80, ping, NULL)); if (fa) DeleteFiber(fa); P_VAL("back to thread", ConvertFiberToThread()); P_NUM("fiber after", IsThreadAFiber()); P_VAL("back to thread twice", ConvertFiberToThread()); P_OK("convert again", home = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH)); ConvertFiberToThread(); return 0;
}
// Dấu phẩy động và thanh ghi phải sống qua lần đổi
static void CALLBACK math(void *p) { double a = (double)(LONG_PTR)p, b = a * 2, c = a * 3, d = a * 5; for (int i = 1;; i++) { SwitchToFiber(home); a += 1; b += a; c += b; d += c; if (a != (double)(LONG_PTR)p + i || c < b) seen = -1; steps++; *(volatile double *)&d = d; } }
static void CALLBACK rounding(void *p) { (void)p; seen = _controlfp(0, 0) & _MCW_RC; _controlfp(_RC_DOWN, _MCW_RC); SwitchToFiber(home); inside = _controlfp(0, 0) & _MCW_RC; SwitchToFiber(home); }
ON_THREAD(state) {
    (void)p; void *f[8]; home = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH); steps = seen = 0; double x = 1.5, y = 2.5, z = 3.5; for (int i = 0; i < 8; i++) f[i] = CreateFiber(0x10000, math, (void *)(LONG_PTR)(i + 1)); for (int i = 0; i < 4000; i++) { x += 1; y += x; z += y * 0.5; SwitchToFiber(f[i % 8]); }
    P_NUM("switches", steps); P_NUM("fiber values kept", seen == 0); printf("home values = %.1f %.1f %.1f\n", x, y, z); for (int i = 0; i < 8; i++) DeleteFiber(f[i]);
    fa = CreateFiberEx(0, 0, FIBER_FLAG_FLOAT_SWITCH, rounding, NULL); _controlfp(_RC_UP, _MCW_RC); SwitchToFiber(fa); P_NUM("rounding at fiber start", seen); P_NUM("rounding at home", _controlfp(0, 0) & _MCW_RC); SwitchToFiber(fa); P_NUM("rounding in fiber later", inside); _controlfp(_RC_NEAR, _MCW_RC); DeleteFiber(fa); return 0;
}
// Ngăn xếp riêng: TIB, giới hạn, đệ quy sâu, ngoại lệ
static int deep(int n) { volatile char pad[2048]; pad[0] = (char)n; return n ? deep(n - 1) + (pad[0] == (char)n) : 0; }
static void CALLBACK stack_fiber(void *p) { ULONG_PTR lo, hi; NT_TIB *t = (NT_TIB *)NtCurrentTeb(); (void)p; GetCurrentThreadStackLimits(&lo, &hi); P_NUM("local inside TIB", (ULONG_PTR)&lo < (ULONG_PTR)t->StackBase && (ULONG_PTR)&lo >= (ULONG_PTR)t->StackLimit); P_NUM("local inside limits", (ULONG_PTR)&lo < hi && (ULONG_PTR)&lo >= lo); P_NUM("limits size", hi - lo); P_NUM("deep call", deep(200)); SwitchToFiber(home); }
static void CALLBACK seh_fiber(void *p) { (void)p; __try { *(volatile int *)16 = 1; } __except (EXCEPTION_EXECUTE_HANDLER) { P_HR("access violation caught in fiber", GetExceptionCode()); } __try { RaiseException(0xE0001234, 0, 0, NULL); } __except (EXCEPTION_EXECUTE_HANDLER) { P_HR("raise caught in fiber", GetExceptionCode()); } __try { __try { SwitchToFiber(home); RaiseException(0xE0004321, 0, 0, NULL); } __finally { seen = 77; } } __except (EXCEPTION_EXECUTE_HANDLER) { P_HR("caught after switching away and back", GetExceptionCode()); } SwitchToFiber(home); }
ON_THREAD(stacks) {
    (void)p; ULONG_PTR lo, hi, lo2, hi2; GetCurrentThreadStackLimits(&lo, &hi); home = ConvertThreadToFiber(NULL); fa = CreateFiberEx(0x4000, 0x100000, 0, stack_fiber, NULL); SwitchToFiber(fa); GetCurrentThreadStackLimits(&lo2, &hi2); P_NUM("home limits restored", lo == lo2 && hi == hi2); DeleteFiber(fa); fa = CreateFiber(0, seh_fiber, NULL); SwitchToFiber(fa); __try { RaiseException(0xE0000001, 0, 0, NULL); } __except (EXCEPTION_EXECUTE_HANDLER) { P_HR("caught at home meanwhile", GetExceptionCode()); } SwitchToFiber(fa); P_NUM("finally ran", seen); DeleteFiber(fa); return 0;
}
// ---- FLS ----
static void CALLBACK fls_cb(void *v) { InterlockedIncrement(&steps); seen += (LONG)(LONG_PTR)v; }
static void CALLBACK fls_fiber(void *p) { inside = FlsGetValue(fls) == NULL; FlsSetValue(fls, p); P_NUM("TLS shared by fibers", (LONG_PTR)TlsGetValue(tls)); TlsSetValue(tls, (void *)66); SwitchToFiber(home); P_NUM("own FLS kept", (LONG_PTR)FlsGetValue(fls)); SwitchToFiber(home); }
ON_THREAD(fls_fibers) {
    (void)p; steps = seen = 0; P_NUM("FlsAlloc", (fls = FlsAlloc(fls_cb)) != FLS_OUT_OF_INDEXES); tls = TlsAlloc(); TlsSetValue(tls, (void *)55); P_VAL("FlsSetValue", FlsSetValue(fls, (void *)100)); home = ConvertThreadToFiber(NULL); P_NUM("value after convert", (LONG_PTR)FlsGetValue(fls)); fa = CreateFiber(0, fls_fiber, (void *)20); SwitchToFiber(fa); P_NUM("fiber starts empty", inside); P_NUM("home FLS untouched", (LONG_PTR)FlsGetValue(fls)); P_NUM("TLS changed by fiber", (LONG_PTR)TlsGetValue(tls)); SwitchToFiber(fa);
    P_NUM("callbacks so far", steps); DeleteFiber(fa); P_NUM("callback on DeleteFiber", steps); P_NUM("callback value", seen); fa = CreateFiber(0, fls_fiber, (void *)30); SwitchToFiber(fa); P_VAL("FlsFree", FlsFree(fls)); P_NUM("callbacks on FlsFree", steps); P_NUM("callback sum", seen); DeleteFiber(fa); P_NUM("none after FlsFree", steps); TlsFree(tls); return 0;
}
static DWORD WINAPI fls_user(void *p) { FlsSetValue(fls, p); return FlsGetValue(fls) == p; }
static DWORD WINAPI fls_holder(void *p) { FlsSetValue(fls, (void *)7); SetEvent(((HANDLE *)p)[0]); WaitForSingleObject(((HANDLE *)p)[1], 4000); return (DWORD)(ULONG_PTR)FlsGetValue(fls); }
static void fls_threads(void) {
    static DWORD all[6000]; HANDLE e[2], h; int n = 0; steps = seen = 0; P_VAL("get 0", FlsGetValue(0) != NULL); P_VAL("set 0", FlsSetValue(0, NULL)); P_VAL("free 0", FlsFree(0)); P_VAL("get 100000", FlsGetValue(100000) != NULL); P_VAL("set 100000", FlsSetValue(100000, NULL)); P_VAL("free unallocated", FlsFree(120)); P_VAL("get unallocated", FlsGetValue(120) != NULL); P_VAL("set unallocated", FlsSetValue(120, (void *)1)); 
    fls = FlsAlloc(fls_cb); P_NUM("index above 0", (LONG)fls > 0); P_VAL("fresh", FlsGetValue(fls) != NULL); P_NUM("thread", join(go(fls_user, (void *)5))); P_NUM("callback at thread exit", steps); P_NUM("value at thread exit", seen); P_NUM("thread with NULL", join(go(fls_user, NULL))); P_NUM("no callback for NULL", steps);
    e[0] = CreateEventW(NULL, FALSE, FALSE, NULL); e[1] = CreateEventW(NULL, FALSE, FALSE, NULL); h = go(fls_holder, e); WaitForSingleObject(e[0], 4000); FlsSetValue(fls, (void *)1); steps = seen = 0; P_VAL("free with two holders", FlsFree(fls)); P_NUM("callbacks for all threads", steps); P_NUM("sum", seen); SetEvent(e[1]); P_NUM("holder sees after free", join(h)); P_NUM("no more callbacks", steps); CloseHandle(e[0]); CloseHandle(e[1]);
    fls = FlsAlloc(NULL); P_NUM("alloc without callback", fls != FLS_OUT_OF_INDEXES); P_NUM("use without callback", join(go(fls_user, (void *)5))); FlsFree(fls); while (n < 6000 && (all[n] = FlsAlloc(NULL)) != FLS_OUT_OF_INDEXES) n++; DWORD err = GetLastError(); P_NUM("more than 1000 slots", n > 1000); P_NUM("full before 6000", n < 6000); P_NUM("error when full", err); for (int i = 0; i < n; i++) FlsFree(all[i]);
}
// ---- fiber sang luồng khác, nhiều fiber, đổi trong callback của hệ thống ----
static void CALLBACK roaming(void *p) { for (;;) { steps++; inside = GetCurrentThreadId(); SwitchToFiber(*(void **)p); } }
static void *where; static DWORD WINAPI other_thread(void *p) { where = ConvertThreadToFiber(NULL); SwitchToFiber(p); ConvertFiberToThread(); return inside == (LONG)GetCurrentThreadId(); }
ON_THREAD(roam) { (void)p; steps = 0; where = home = ConvertThreadToFiber(NULL); fa = CreateFiber(0, roaming, &where); SwitchToFiber(fa); P_NUM("runs here", inside == (LONG)GetCurrentThreadId()); for (int i = 0; i < 5; i++) { char k[40]; sprintf(k, "runs on other thread %d", i); P_NUM(k, join(go(other_thread, fa))); } where = home; SwitchToFiber(fa); P_NUM("back here", inside == (LONG)GetCurrentThreadId()); P_NUM("steps", steps); DeleteFiber(fa); return 0; }
static void CALLBACK brief(void *p) { InterlockedExchangeAdd(&seen, (LONG)(LONG_PTR)p); SwitchToFiber(home); }
ON_THREAD(many) { (void)p; static void *f[512]; int n = 0; seen = 0; home = ConvertThreadToFiber(NULL); for (int i = 0; i < 512; i++) n += (f[i] = CreateFiberEx(0x1000, 0x10000, 0, brief, (void *)1)) != NULL; P_NUM("created 512", n); for (int i = 0; i < 512; i++) if (f[i]) SwitchToFiber(f[i]); P_NUM("ran", seen); for (int i = 0; i < 512; i++) if (f[i]) DeleteFiber(f[i]); return 0; }
static BOOL CALLBACK in_callback(INIT_ONCE *o, void *p, void **c) { (void)o; (void)c; double keep = 1.25; for (int i = 0; i < 10; i++) { SwitchToFiber(p); keep *= 2; } return keep == 1280.0; }
static void CALLBACK counts(void *p) { (void)p; for (;;) { steps++; SwitchToFiber(home); } }
ON_THREAD(in_system_callback) { (void)p; INIT_ONCE o = INIT_ONCE_STATIC_INIT; steps = 0; home = ConvertThreadToFiber(NULL); fa = CreateFiber(0, counts, NULL); SwitchToFiber(fa); P_NUM("switch inside InitOnce callback", InitOnceExecuteOnce(&o, in_callback, fa, NULL)); P_NUM("steps", steps); SwitchToFiber(fa); P_NUM("steps after", steps); return 0; }
static void CALLBACK once_fiber(void *p) { INIT_ONCE o = INIT_ONCE_STATIC_INIT; P_NUM("callback on fiber stack", InitOnceExecuteOnce(&o, in_callback, p, NULL)); SwitchToFiber(home); }
ON_THREAD(callback_on_fiber) { (void)p; steps = 0; home = ConvertThreadToFiber(NULL); fb = CreateFiber(0, counts, NULL); fa = CreateFiber(0, once_fiber, home); for (int i = 0; i < 11; i++) SwitchToFiber(fa); P_NUM("alive at home", 1); return 0; }
static void CALLBACK returns(void *p) { (void)p; steps++; }
static DWORD WINAPI fiber_returns(void *p) { (void)p; ConvertThreadToFiber(NULL); SwitchToFiber(CreateFiber(0, returns, NULL)); return 44; }
static DWORD WINAPI fiber_deletes_self(void *p) { (void)p; DeleteFiber(ConvertThreadToFiber(NULL)); return 45; }
static void ends(void) { steps = 0; P_NUM("fiber function returns", join(go(fiber_returns, NULL))); P_NUM("ran", steps); P_NUM("deleting current fiber", join(go(fiber_deletes_self, NULL))); }
PROBE_MAIN({ "basics", basics }, { "state", state }, { "stacks", stacks }, { "fls_fibers", fls_fibers }, { "fls_threads", fls_threads }, { "roam", roam }, { "many", many }, { "in_system_callback", in_system_callback }, { "callback_on_fiber", callback_on_fiber }, { "ends", ends })
