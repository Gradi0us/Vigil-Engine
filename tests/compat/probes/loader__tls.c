// Biến luồng: __declspec(thread) trong EXE và DLL nạp muộn, TLS callback, TlsAlloc, FlsAlloc
#include "probe.h"
#include "loader__pe.h"
static __declspec(thread) int ev = 111; static __declspec(thread) int ez; static __declspec(thread) double ed = 2.5; static __declspec(thread) wchar_t ew[8] = L"tls"; static __declspec(thread) char big[70000];
static LONG cb_attach, cb_tattach, cb_tdetach; static int before_main;
static void NTAPI callback(void *h, DWORD reason, void *r) { (void)h; (void)r; if (reason == 1) cb_attach++; if (reason == 2) InterlockedIncrement(&cb_tattach); if (reason == 3) InterlockedIncrement(&cb_tdetach); }
#ifdef _WIN64
#pragma comment(linker, "/INCLUDE:_tls_used")
#pragma comment(linker, "/INCLUDE:vp_tls_cb")
#pragma const_seg(".CRT$XLM")
extern const PIMAGE_TLS_CALLBACK vp_tls_cb;
const PIMAGE_TLS_CALLBACK vp_tls_cb = callback;
#pragma const_seg()
#else
#pragma comment(linker, "/INCLUDE:__tls_used")
#pragma comment(linker, "/INCLUDE:_vp_tls_cb")
#pragma data_seg(".CRT$XLM")
PIMAGE_TLS_CALLBACK vp_tls_cb = callback;
#pragma data_seg()
#endif
extern DWORD _tls_index;
typedef struct { int v, z, d, w, b, v2; } Seen;
static DWORD WINAPI exe_thread(void *p) { Seen *s = p; s->v = ev; s->z = ez; s->d = ed == 2.5; s->w = ew[0] == 't'; s->b = big[0] == 0 && big[69999] == 0; ev = 7; big[5] = 1; s->v2 = ev; return 0; }
static DWORD run(LPTHREAD_START_ROUTINE f, void *p) { HANDLE t = CreateThread(NULL, 0, f, p, 0, NULL); DWORD r = WaitForSingleObject(t, 5000), c = 0; GetExitCodeThread(t, &c); CloseHandle(t); return r ? 0xdead : c; }

static void exe_static(void) {
    Seen s = { 0 }; P_NUM("init", ev); P_NUM("zero", ez); P_NUM("double", ed == 2.5); P_WSTR("wide", ew);
    ev = 222; ez = 5; run(exe_thread, &s);
    P_NUM("thread_init", s.v); P_NUM("thread_zero", s.z); P_NUM("thread_double", s.d); P_NUM("thread_wide", s.w); P_NUM("thread_big", s.b); P_NUM("thread_write", s.v2); P_NUM("main_kept", ev); P_NUM("exe_index", _tls_index);
}
static void callbacks(void) {
    P_NUM("attach_before_main", before_main); LONG a = cb_tattach, d = cb_tdetach; run(exe_thread, &(Seen){ 0 });
    P_NUM("thread_attach", cb_tattach - a >= 1); P_NUM("thread_detach", cb_tdetach - d >= 1);
}
typedef struct { HANDLE go, ready; int v, z, after; const char *t; int text_ok, aligned; int (*get)(void); void (*set)(int); int (*zero)(void); const char *(*text)(void); int (*al)(void); } Late;
static DWORD WINAPI late_thread(void *p) { // sinh ra trước khi DLL được nạp
    Late *l = p; SetEvent(l->ready); if (WaitForSingleObject(l->go, 5000) || !l->get) return 1;
    l->v = l->get(); l->z = l->zero(); l->text_ok = !strcmp(l->text(), "dll tls"); l->aligned = l->al(); l->set(55); l->after = l->get(); return 0;
}
static void late_dll(void) {
    Late l = { 0 }; l.go = CreateEventA(NULL, TRUE, FALSE, NULL); l.ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    HANDLE t = CreateThread(NULL, 0, late_thread, &l, 0, NULL); WaitForSingleObject(l.ready, 5000);
    HMODULE m = LoadLibraryA("loader__tls.dll"); L_OK("load", m); if (!m) { SetEvent(l.go); WaitForSingleObject(t, 5000); return; }
    l.get = (int (*)(void))GetProcAddress(m, "tls_get"); l.set = (void (*)(int))GetProcAddress(m, "tls_set"); l.zero = (int (*)(void))GetProcAddress(m, "tls_zero"); l.text = (const char *(*)(void))GetProcAddress(m, "tls_text"); l.al = (int (*)(void))GetProcAddress(m, "tls_aligned");
    int (*index)(void) = (int (*)(void))GetProcAddress(m, "tls_index"), (*cb)(int) = (int (*)(int))GetProcAddress(m, "tls_cb");
    P_NUM("main_init", l.get()); P_NUM("main_aligned", l.al()); P_STR("main_text", l.text()); l.set(77); P_NUM("main_set", l.get());
    SetEvent(l.go); P_NUM("old_thread_done", WaitForSingleObject(t, 5000)); CloseHandle(t);
    P_NUM("old_thread_init", l.v); P_NUM("old_thread_zero", l.z); P_NUM("old_thread_text", l.text_ok); P_NUM("old_thread_aligned", l.aligned); P_NUM("old_thread_set", l.after); P_NUM("main_kept", l.get());
    P_NUM("index_nonzero", index() > 0); P_NUM("cb_before_dllmain", cb(0)); P_NUM("cb_attach", cb(1));
    int a = cb(2), d = cb(3); run(exe_thread, &(Seen){ 0 }); P_NUM("cb_thread_attach", cb(2) > a); P_NUM("cb_thread_detach", cb(3) > d);
    P_NUM("disable_calls_with_tls", DisableThreadLibraryCalls(m)); a = cb(2); run(exe_thread, &(Seen){ 0 }); P_NUM("cb_after_disable", cb(2) > a);
    FreeLibrary(m); P_NUM("gone", GetModuleHandleA("loader__tls.dll") == NULL);
    m = LoadLibraryA("loader__tls.dll"); int (*get)(void) = m ? (int (*)(void))GetProcAddress(m, "tls_get") : NULL; P_NUM("reload_init", get ? get() : -1); if (m) FreeLibrary(m);
    int bad = 0; for (int i = 0; i < 200; i++) { m = LoadLibraryA("loader__tls.dll"); if (!m) { bad++; continue; } get = (int (*)(void))GetProcAddress(m, "tls_get"); if (get() != 321) bad++; FreeLibrary(m); } P_NUM("cycles_bad", bad);
    P_NUM("exe_unharmed", ez == 0 || ez == 5);
}
static DWORD tls_slot; static DWORD WINAPI slot_thread(void *p) { (void)p; int z = TlsGetValue(tls_slot) == NULL; TlsSetValue(tls_slot, (void *)9); return z && TlsGetValue(tls_slot) == (void *)9; }
static void dynamic(void) {
    static DWORD s[1200]; int n = 0; tls_slot = TlsAlloc(); P_NUM("alloc", tls_slot != TLS_OUT_OF_INDEXES);
    P_VAL("get_empty", TlsGetValue(tls_slot) != NULL); L_OK("set", TlsSetValue(tls_slot, (void *)3)); P_NUM("other_thread", run(slot_thread, NULL)); P_NUM("main_kept", (ULONG_PTR)TlsGetValue(tls_slot)); L_OK("free", TlsFree(tls_slot));
    P_VAL("free_twice", TlsFree(tls_slot)); P_VAL("set_bad", TlsSetValue(5000, 0)); P_VAL("get_bad", TlsGetValue(5000) != NULL); P_VAL("free_bad", TlsFree(5000));
    while (n < 1200 && (s[n] = TlsAlloc()) != TLS_OUT_OF_INDEXES) n++; P_NUM("over_1000", n > 1000); P_NUM("max_index_1087", n && s[n - 1] <= 1087); P_NUM("exhausted_err", n < 1200 ? (int)GetLastError() : 0);
    if (n) { TlsSetValue(s[n - 1], (void *)12); P_NUM("expansion_slot", (ULONG_PTR)TlsGetValue(s[n - 1])); } while (n) TlsFree(s[--n]);
    tls_slot = TlsAlloc(); P_NUM("reused_zero", TlsGetValue(tls_slot) == NULL); TlsFree(tls_slot);
}
static LONG fls_calls, fls_sum; static DWORD fls_slot; static void WINAPI fls_cb(void *v) { InterlockedIncrement(&fls_calls); InterlockedExchangeAdd(&fls_sum, (LONG)(LONG_PTR)v); }
static DWORD WINAPI fls_thread(void *p) { FlsSetValue(fls_slot, p); return FlsGetValue(fls_slot) == p; }
static void fiber_local(void) {
    fls_slot = FlsAlloc(fls_cb); P_NUM("alloc", fls_slot != FLS_OUT_OF_INDEXES); P_VAL("get_empty", FlsGetValue(fls_slot) != NULL);
    P_NUM("thread", run(fls_thread, (void *)10)); P_NUM("cb_on_thread_exit", fls_calls); P_NUM("cb_value", fls_sum); run(fls_thread, NULL); P_NUM("cb_null_value", fls_calls);
    FlsSetValue(fls_slot, (void *)4); L_OK("free", FlsFree(fls_slot)); P_NUM("cb_on_free", fls_calls); P_NUM("cb_sum", fls_sum); P_VAL("free_twice", FlsFree(fls_slot)); P_VAL("free_bad", FlsFree(0xffffffff)); P_VAL("get_bad", FlsGetValue(0xffffffff) != NULL); P_VAL("set_bad", FlsSetValue(0xffffffff, NULL));
}
int main(int argc, char **argv) { static const P_Section s[] = { { "exe_static", exe_static }, { "callbacks", callbacks }, { "late_dll", late_dll }, { "dynamic", dynamic }, { "fiber_local", fiber_local } }; before_main = cb_attach; return probe_main(argc, argv, s, 5); }
