// Ngoại lệ có cấu trúc: __try/__except/__finally, lỗi phần cứng, RaiseException, trang canh, handler vectored, bộ lọc cuối.
#include "../probe.h"
#include <intrin.h>
#include <setjmp.h>
#include <stdint.h>
#include <process.h>
#pragma warning(disable: 4702 4723 4717)

static char lg[256]; // nhật ký thứ tự gọi, mỗi bước một chữ
static void LG(char ch) { size_t n = strlen(lg); if (n < sizeof lg - 1) { lg[n] = ch; lg[n + 1] = 0; } }
static void LGR(void) { lg[0] = 0; }
#ifdef _M_X64
#define CIP(c) (c)->Rip
#else
#define CIP(c) (c)->Eip
#endif

static EXCEPTION_RECORD last; static int last_ctx_ip_matches;
static int keep(EXCEPTION_POINTERS *p) { last = *p->ExceptionRecord; last_ctx_ip_matches = (void *)(UINT_PTR)CIP(p->ContextRecord) == p->ExceptionRecord->ExceptionAddress; return EXCEPTION_EXECUTE_HANDLER; }
static int in_exe(const void *a) { HMODULE m = NULL; return GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) && m == GetModuleHandleA(NULL); }
static void show(const char *n) { char t[64]; sprintf(t, "%s_code", n); P_HR(t, last.ExceptionCode); sprintf(t, "%s_flags", n); P_NUM(t, last.ExceptionFlags & 1); sprintf(t, "%s_params", n); P_NUM(t, last.NumberParameters); sprintf(t, "%s_addr", n); printf("%s = nonnull%d exe%d ip%d\n", t, last.ExceptionAddress != NULL, in_exe(last.ExceptionAddress), last_ctx_ip_matches); }
#define CATCH(name, body) do { memset(&last, 0, sizeof last); __try { body; P_NUM(name "_not_raised", 1); } __except (keep(GetExceptionInformation())) { show(name); } } while (0)

static volatile int zero = 0, one = 1, minus = -1, imin = (int)0x80000000, sink; static volatile long long lmin = (-9223372036854775807ll - 1), lminus = -1, lsink;
static int divs[8] = { 5, 0, -1, 0, 3, -1, 0, 7 };
__declspec(noinline) static int div_mem(int a, const int *t, size_t i) { return a / t[i]; }       // số chia nằm ở bộ nhớ, có chỉ số nhân 4
__declspec(noinline) static unsigned udiv_mem(unsigned a, const unsigned *t, size_t i) { return a % t[i]; }
static void *volatile nullp = NULL;

static void hardware(void) {
    char *pg = (char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY); DWORD o;
    CATCH("read_null", sink = *(volatile int *)nullp); P_NUM("read_null_kind", last.ExceptionInformation[0]); P_NUM("read_null_at", last.ExceptionInformation[1]);
    CATCH("read_low", sink = ((volatile int *)nullp)[10]); P_NUM("read_low_at", last.ExceptionInformation[1]);
    CATCH("write_null", *(volatile int *)nullp = 1); P_NUM("write_null_kind", last.ExceptionInformation[0]);
    CATCH("write_readonly", *(volatile char *)(pg + 5) = 1); P_NUM("write_readonly_kind", last.ExceptionInformation[0]); P_NUM("write_readonly_at", (long long)(last.ExceptionInformation[1] - (ULONG_PTR)pg));
    CATCH("rmw_readonly", ++*(volatile int *)(pg + 8)); P_NUM("rmw_readonly_kind", last.ExceptionInformation[0]); CATCH("locked_readonly", InterlockedIncrement((volatile LONG *)(pg + 16))); P_NUM("locked_readonly_kind", last.ExceptionInformation[0]);
    VirtualProtect(pg, 4096, PAGE_NOACCESS, &o); CATCH("read_noaccess", sink = *(volatile char *)(pg + 7)); P_NUM("read_noaccess_at", (long long)(last.ExceptionInformation[1] - (ULONG_PTR)pg));
    VirtualProtect(pg, 4096, PAGE_READWRITE, &o); pg[0] = (char)0xc3; CATCH("exec_nx", ((void (*)(void))(void *)pg)()); P_NUM("exec_nx_kind", last.ExceptionInformation[0]); P_NUM("exec_nx_at", (long long)(last.ExceptionInformation[1] - (ULONG_PTR)pg));
    CATCH("call_null", ((void (*)(void))nullp)()); P_NUM("call_null_kind", last.ExceptionInformation[0]); P_NUM("call_null_at", last.ExceptionInformation[1]);
    CATCH("memcpy_null", memcpy((void *)pg, (const void *)nullp, 64)); P_NUM("memcpy_null_kind", last.ExceptionInformation[0]);
    VirtualFree(pg, 0, MEM_RELEASE);
#ifdef _M_X64
    { void *volatile nc = (void *)0x8000000000000000ull; CATCH("noncanonical", sink = *(volatile int *)nc); }
#endif
}
static void divide(void) {
    CATCH("div0", sink = one / zero); CATCH("mod0", sink = one % zero); CATCH("udiv0", sink = (int)((unsigned)one / (unsigned)zero)); CATCH("int_overflow", sink = imin / minus); CATCH("mod_overflow", sink = imin % minus); CATCH("div0_64", lsink = lmin / (lminus + 1)); CATCH("int_overflow_64", lsink = lmin / lminus);
    CATCH("div0_mem", sink = div_mem(10, divs, 3)); CATCH("div0_mem6", sink = div_mem(10, divs, 6)); CATCH("overflow_mem", sink = div_mem(imin, divs, 5)); CATCH("umod0_mem", sink = (int)udiv_mem(10, (const unsigned *)divs, 1)); P_NUM("div_mem_ok", div_mem(10, divs, 7));
#ifdef _M_X64
    { unsigned long long r; volatile unsigned long long hi = 1; CATCH("udiv128", lsink = (long long)_udiv128(hi - 1, 100, 7, &r)); P_NUM("udiv128_value", lsink); CATCH("udiv128_overflow", lsink = (long long)_udiv128(hi, 0, 1, &r)); CATCH("udiv128_zero", lsink = (long long)_udiv128(0, hi, hi - 1, &r)); }
#endif
}
static void opcodes(void) {
    CATCH("ud2", __ud2()); CATCH("int3", __debugbreak()); if (last.NumberParameters) P_NUM("int3_info", last.ExceptionInformation[0]); CATCH("hlt", __halt()); CATCH("in", sink = __inbyte(0x80)); CATCH("rdmsr", lsink = (long long)__readmsr(0x10)); CATCH("int2c", __int2c());
}

static void raise_args(void) {
    ULONG_PTR a[20]; int i; for (i = 0; i < 20; i++) a[i] = (ULONG_PTR)i * 3 + 1;
    CATCH("custom", RaiseException(0xE0001234, 0, 3, a)); printf("custom_args = %d %d %d\n", (int)last.ExceptionInformation[0], (int)last.ExceptionInformation[1], (int)last.ExceptionInformation[2]); CATCH("fifteen", RaiseException(0xE0000001, 0, 15, a)); P_NUM("fifteen_last", last.ExceptionInformation[14]); CATCH("too_many", RaiseException(0xE0000002, 0, 20, a)); CATCH("null_args", RaiseException(0xE0000003, 0, 5, NULL)); CATCH("bit28_cleared", RaiseException(0xFFFFFFFF, 0, 0, NULL)); CATCH("noncont", RaiseException(0xE0000004, EXCEPTION_NONCONTINUABLE, 0, NULL)); CATCH("zero_code", RaiseException(0, 0, 0, NULL)); CATCH("info_code", RaiseException(0x40000001, 0, 0, NULL)); CATCH("access_code", RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, NULL));
    { ULONG_PTR t[4]; t[0] = 0x1000; t[1] = (ULONG_PTR)"probe"; t[2] = (ULONG_PTR)(DWORD)-1; t[3] = 0; CATCH("thread_name", RaiseException(0x406D1388, 0, sizeof(void *) == 8 ? 3 : 4, t)); }
    CATCH("dbg_control_c", RaiseException(DBG_CONTROL_C, 0, 0, NULL));
}

static int filt(int r, char ch) { LG(ch); return r; }
static int nc_filter(EXCEPTION_POINTERS *p) { DWORD c = p->ExceptionRecord->ExceptionCode; LG(c == 0xE0000005 ? 'o' : c == EXCEPTION_NONCONTINUABLE_EXCEPTION ? 'n' : '?'); if (c != 0xE0000005) { P_NUM("noncont_has_chain", p->ExceptionRecord->ExceptionRecord != NULL); return 1; } return -1; }
static void finals(int mode) { __try { LG('a'); if (mode == 1) RaiseException(0xE0000006, 0, 0, NULL); if (mode == 2) __leave; if (mode == 3) return; LG('b'); } __finally { LG(AbnormalTermination() ? 'A' : 'N'); } LG('c'); }
static int loops(void) { int i, n = 0; for (i = 0; i < 5; i++) { __try { if (i == 1) continue; if (i == 3) break; n += i; } __finally { n += 100; } } return n; }
__declspec(noinline) static int deep(int n) { volatile int k = n; int r = 0; __try { if (n) r = deep(n - 1) + 1; else RaiseException(0xE0000007, 0, 0, NULL); } __finally { if (AbnormalTermination()) LG((char)('0' + k)); } return r; }
static jmp_buf jb; __declspec(noinline) static void jump_out(void) { __try { LG('x'); longjmp(jb, 3); } __finally { LG('F'); } }
static void order(void) {
    LGR(); finals(0); P_STR("finally_normal", lg); LGR(); finals(2); P_STR("finally_leave", lg); LGR(); finals(3); P_STR("finally_return", lg); LGR(); __try { finals(1); } __except (filt(1, 'f')) { LG('h'); } P_STR("finally_raise", lg); // bộ lọc chạy trước __finally
    P_NUM("finally_loop", loops()); LGR(); __try { deep(5); } __except (filt(1, 'f')) { LG('h'); } P_STR("deep_unwind", lg);
    LGR(); __try { __try { RaiseException(0xE0000008, 0, 0, NULL); LG('!'); } __except (filt(0, '1')) { LG('!'); } } __except (filt(1, '2')) { LG('h'); } P_STR("search_outer", lg); LGR(); __try { RaiseException(0xE0000009, 0, 0, NULL); LG('r'); } __except (filt(-1, '1')) { LG('!'); } P_STR("continue_execution", lg);
    LGR(); __try { __try { RaiseException(0xE000000A, 0, 0, NULL); } __except (filt(1, '1')) { LG('h'); RaiseException(0xE000000B, 0, 0, NULL); } } __except (filt(GetExceptionCode() == 0xE000000B, '2')) { LG('H'); } P_STR("raise_in_handler", lg); LGR(); __try { __try { RaiseException(0xE000000C, 0, 0, NULL); } __finally { LG('f'); RaiseException(0xE000000D, 0, 0, NULL); } } __except (filt(1, 'x')) { P_HR("raise_in_finally_code", GetExceptionCode()); } P_STR("raise_in_finally", lg);
    LGR(); __try { RaiseException(0xE0000005, EXCEPTION_NONCONTINUABLE, 0, NULL); } __except (nc_filter(GetExceptionInformation())) { LG('h'); } P_STR("noncontinuable", lg);
    LGR(); { volatile int r = setjmp(jb); if (!r) jump_out(); P_NUM("longjmp_value", r); } P_STR("longjmp_finally", lg);
}
static int nested_filter(EXCEPTION_POINTERS *p) { int r = 0; LG('('); __try { r = *(volatile int *)nullp; } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) { LG('v'); r = 1; } LG(')'); return p->ExceptionRecord->ExceptionCode == 0xE000000E ? r : 0; }
static void nested(void) {
    int i, n = 0; LGR(); __try { RaiseException(0xE000000E, 0, 0, NULL); } __except (nested_filter(GetExceptionInformation())) { LG('h'); } P_STR("fault_in_filter", lg);
    for (i = 0; i < 2000; i++) { __try { if (i & 1) RaiseException(0xE000000F, 0, 0, NULL); else sink = *(volatile int *)nullp; } __except (1) { n++; } } P_NUM("many", n);
}

// Sửa nguyên nhân rồi chạy tiếp đúng lệnh vừa lỗi
static char *page; static int fixes;
static int fix_filter(EXCEPTION_POINTERS *p) { DWORD o; fixes++; if (p->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return 0; return VirtualProtect(page, 4096, PAGE_READWRITE, &o) ? EXCEPTION_CONTINUE_EXECUTION : 0; }
static int guard_filter(EXCEPTION_POINTERS *p) { fixes++; last = *p->ExceptionRecord; return p->ExceptionRecord->ExceptionCode == EXCEPTION_GUARD_PAGE ? EXCEPTION_CONTINUE_EXECUTION : 0; }
static void fixup(void) {
    int v = 0; MEMORY_BASIC_INFORMATION mb; page = (char *)VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS); if (!page) { P_SKIP("fixup"); return; }
    __try { *(volatile int *)(page + 40) = 1234; v = *(volatile int *)(page + 40); } __except (fix_filter(GetExceptionInformation())) { v = -1; } printf("fix_noaccess = %d %d\n", v, fixes);
    fixes = 0; { DWORD o; VirtualProtect(page, 4096, PAGE_READWRITE | PAGE_GUARD, &o); } __try { v = *(volatile int *)(page + 40); v += *(volatile int *)(page + 44); } __except (guard_filter(GetExceptionInformation())) { v = -1; } printf("guard_continue = %d %d\n", v, fixes); P_NUM("guard_params", last.NumberParameters); P_NUM("guard_kind", last.ExceptionInformation[0]); P_NUM("guard_at", (long long)(last.ExceptionInformation[1] - (ULONG_PTR)page)); VirtualQuery(page, &mb, sizeof mb); P_HR("guard_gone_protect", mb.Protect);
    fixes = 0; { DWORD o; VirtualProtect(page, 4096, PAGE_READWRITE | PAGE_GUARD, &o); } __try { *(volatile int *)(page + 40) = 5; v = *(volatile int *)(page + 40); } __except (guard_filter(GetExceptionInformation())) { v = -1; } printf("guard_write = %d %d kind%d\n", v, fixes, (int)last.ExceptionInformation[0]);
    fixes = 0; { DWORD o; VirtualProtect(page, 8192, PAGE_READONLY, &o); } { int i; for (i = 0; i < 64; i++) __try { ((volatile unsigned char *)page)[i] = (unsigned char)i; } __except (fix_filter(GetExceptionInformation())) { v = -1; } } printf("readonly_fix = %d %d\n", ((unsigned char *)page)[63], fixes); VirtualFree(page, 0, MEM_RELEASE);
}

static int veh_mode;
static LONG CALLBACK v1(EXCEPTION_POINTERS *p) { LG('1'); if (veh_mode == 1 && p->ExceptionRecord->ExceptionCode == 0xE0000010) return EXCEPTION_CONTINUE_EXECUTION; return EXCEPTION_CONTINUE_SEARCH; }
static LONG CALLBACK v2(EXCEPTION_POINTERS *p) { LG('2'); if (veh_mode == 2 && p->ExceptionRecord->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION) { CIP(p->ContextRecord) += 2; return EXCEPTION_CONTINUE_EXECUTION; } if (veh_mode == 3 && p->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT) { CIP(p->ContextRecord) += 1; return EXCEPTION_CONTINUE_EXECUTION; } return EXCEPTION_CONTINUE_SEARCH; }
static LONG CALLBACK c1(EXCEPTION_POINTERS *p) { (void)p; LG('c'); return EXCEPTION_CONTINUE_SEARCH; }
static LONG CALLBACK c2(EXCEPTION_POINTERS *p) { (void)p; LG('d'); return EXCEPTION_CONTINUE_SEARCH; }
static LONG CALLBACK c3(EXCEPTION_POINTERS *p) { (void)p; LG('e'); return EXCEPTION_CONTINUE_EXECUTION; }
static void vectored(void) {
    PVOID a = AddVectoredExceptionHandler(0, v1), b, c, d, e; P_NUM("add", a != NULL); LGR(); __try { RaiseException(0xE0000010, 0, 0, NULL); } __except (filt(1, 'f')) { LG('h'); } P_STR("before_seh", lg);
    b = AddVectoredExceptionHandler(1, v2); LGR(); __try { RaiseException(0xE0000010, 0, 0, NULL); } __except (filt(1, 'f')) { LG('h'); } P_STR("first_goes_first", lg); veh_mode = 1; LGR(); __try { RaiseException(0xE0000010, 0, 0, NULL); LG('r'); } __except (filt(1, 'f')) { LG('h'); } P_STR("continue", lg);
    c = AddVectoredContinueHandler(0, c1); d = AddVectoredContinueHandler(1, c2); LGR(); __try { RaiseException(0xE0000010, 0, 0, NULL); LG('r'); } __except (filt(1, 'f')) { LG('h'); } P_STR("continue_handlers", lg); LGR(); __try { RaiseException(0xE0000011, 0, 0, NULL); LG('r'); } __except (filt(-1, 'f')) { LG('h'); } P_STR("continue_handlers_after_filter", lg); LGR(); __try { RaiseException(0xE0000011, 0, 0, NULL); LG('r'); } __except (filt(1, 'f')) { LG('h'); } P_STR("no_continue_handlers_on_catch", lg);
    e = AddVectoredContinueHandler(1, c3); LGR(); __try { RaiseException(0xE0000010, 0, 0, NULL); LG('r'); } __except (filt(1, 'f')) { LG('h'); } P_STR("continue_handler_stops", lg); P_NUM("remove_vch", RemoveVectoredContinueHandler(e) != 0); RemoveVectoredContinueHandler(c); RemoveVectoredContinueHandler(d);
    veh_mode = 2; LGR(); __ud2(); LG('r'); P_STR("skip_ud2", lg); veh_mode = 3; LGR(); __debugbreak(); LG('r'); P_STR("skip_int3", lg); veh_mode = 0;
    P_NUM("remove", RemoveVectoredExceptionHandler(a) != 0); P_NUM("remove_twice", RemoveVectoredExceptionHandler(a) != 0); LGR(); __try { sink = *(volatile int *)nullp; } __except (filt(1, 'f')) { LG('h'); } P_STR("after_remove", lg); RemoveVectoredExceptionHandler(b);
    veh_mode = 0; a = AddVectoredExceptionHandler(1, v1); LGR(); OutputDebugStringA("probe"); P_STR("output_debug_string", lg); { ULONG_PTR t[4]; t[0] = 0x1000; t[1] = (ULONG_PTR)"probe"; t[2] = (ULONG_PTR)(DWORD)-1; t[3] = 0; LGR(); __try { RaiseException(0x406D1388, 0, sizeof(void *) == 8 ? 3 : 4, t); } __except (1) { LG('h'); } P_STR("thread_name_seen", lg); } RemoveVectoredExceptionHandler(a);
}

static LONG WINAPI top(EXCEPTION_POINTERS *p) { DWORD o; LG('T'); last = *p->ExceptionRecord; if (p->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) { VirtualProtect(page, 4096, PAGE_READWRITE, &o); return EXCEPTION_CONTINUE_EXECUTION; } return p->ExceptionRecord->ExceptionCode == 0xE0000012 ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH; }
static DWORD WINAPI top_thread(void *a) { (void)a; __try { RaiseException(0xE0000012, 0, 0, NULL); LG('r'); } __finally { LG('N'); } *(volatile int *)(page + 12) = 77; LG(*(volatile int *)(page + 12) == 77 ? 'w' : '!'); return 6; }
static void unhandled(void) {
    LPTOP_LEVEL_EXCEPTION_FILTER old; HANDLE h; DWORD code = 0; LGR(); page = (char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY); old = SetUnhandledExceptionFilter(top); P_NUM("returns_previous", SetUnhandledExceptionFilter(top) == top);
    if (IsDebuggerPresent()) { P_SKIP("top_filter"); } else { h = CreateThread(NULL, 0, top_thread, NULL, 0, NULL); P_NUM("wait", WaitForSingleObject(h, 5000)); GetExitCodeThread(h, &code); P_NUM("exit", code); P_STR("order", lg); P_HR("last_code", last.ExceptionCode); CloseHandle(h); }
    SetUnhandledExceptionFilter(old); VirtualFree(page, 0, MEM_RELEASE);
}

// Thanh ghi và chế độ số thực còn nguyên sau khi bắt lỗi; CONTEXT có nội dung đúng
static DWORD ctx_flags; static int ctx_bad; static unsigned ctx_mx;
static int ctx_filter(EXCEPTION_POINTERS *p) {
    CONTEXT *c = p->ContextRecord; ctx_flags = c->ContextFlags;
#ifdef _M_X64
    ctx_bad = !(c->Rsp && c->SegCs == 0x33 && c->SegSs == 0x2b); ctx_mx = c->MxCsr;
#else
    ctx_bad = !(c->Esp && (c->SegCs & 0xffff) == 0x23 && (c->SegSs & 0xffff) == 0x2b); ctx_mx = *(unsigned *)(c->ExtendedRegisters + 24);
#endif
    return 1;
}
static void context(void) {
    volatile double a = 1.25, b = 2.5, c = 0; int i, s = 0; unsigned mx = _mm_getcsr();
    __try { for (i = 0; i < 10; i++) { s += i; c += a * b; if (i == 7) sink = *(volatile int *)nullp; } } __except (ctx_filter(GetExceptionInformation())) { c += 1; } printf("locals = %d %.4f\n", s, c); P_NUM("ctx_bad", ctx_bad);
#ifdef _M_X64
    P_HR("ctx_flags", ctx_flags & 0x10000f);
#else
    P_HR("ctx_flags", ctx_flags & 0x1003f);
#endif
    P_HR("ctx_mxcsr", ctx_mx & 0xffc0); _mm_setcsr((mx & ~0x6000u) | 0x4000); __try { sink = *(volatile int *)nullp; } __except (1) { } P_HR("mxcsr_after_catch", _mm_getcsr() & 0x6000); _mm_setcsr(mx);
    { CONTEXT cx; memset(&cx, 0, sizeof cx); cx.ContextFlags = CONTEXT_FULL; RtlCaptureContext(&cx); P_NUM("capture_ip_in_exe", in_exe((void *)(UINT_PTR)CIP(&cx))); } { void *bt[16]; USHORT n = RtlCaptureStackBackTrace(0, 16, bt, NULL); P_NUM("backtrace_some", n > 1); P_NUM("backtrace_first_in_exe", n && in_exe(bt[0])); }
}
// Ngoại lệ đi xuyên qua mã của hệ điều hành về hàm của chương trình
static BOOL CALLBACK enum_cb(LPWSTR n, DWORD f, LPARAM p) { (void)n; (void)f; (void)p; LG('e'); RaiseException(0xE0000013, 0, 0, NULL); return FALSE; }
static LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_APP) { __try { sink = *(volatile int *)nullp; } __except (1) { return 99; } } return DefWindowProcA(h, m, w, l); }
#pragma comment(lib, "user32.lib")
static void callbacks(void) {
    WNDCLASSA wc; HWND h; LGR(); __try { EnumSystemLocalesEx(enum_cb, LOCALE_ALL, 0, NULL); LG('!'); } __except (filt(1, 'f')) { LG('h'); } P_STR("through_enum", lg);
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = wnd; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "CpuProbeSeh"; RegisterClassA(&wc); h = CreateWindowExA(0, "CpuProbeSeh", "", 0, 0, 0, 10, 10, HWND_MESSAGE, NULL, wc.hInstance, NULL); if (h) { P_NUM("caught_in_wndproc", SendMessageA(h, WM_APP, 0, 0)); DestroyWindow(h); } else P_SKIP("caught_in_wndproc");
}
static int step_filter(EXCEPTION_POINTERS *p) { fixes++; last = *p->ExceptionRecord; return p->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP ? EXCEPTION_CONTINUE_EXECUTION : 0; }
static void single_step(void) { // cờ bẫy TF: lớp chống gỡ lỗi của game hay thử
    fixes = 0; memset(&last, 0, sizeof last); __try { __writeeflags(__readeflags() | 0x100); sink = 1; sink = 2; } __except (step_filter(GetExceptionInformation())) { } P_NUM("trapped", fixes > 0); P_HR("code", last.ExceptionCode);
}

PROBE_MAIN({ "hardware", hardware }, { "divide", divide }, { "opcodes", opcodes }, { "raise_args", raise_args }, { "order", order }, { "nested", nested }, { "fixup", fixup }, { "vectored", vectored }, { "unhandled", unhandled }, { "context", context }, { "callbacks", callbacks }, { "single_step", single_step })
