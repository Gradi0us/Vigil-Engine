// dbghelp như bộ báo sập game dùng: ký hiệu, module, đi lùi ngăn xếp, minidump, tên C++
#include "probe.h"
#include "loader__pe.h"
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
__declspec(dllexport) __declspec(noinline) int dbg_marker(int x) { return x * 3 + (int)GetCurrentProcessId() * 0; }
typedef struct { SYMBOL_INFO s; char name[256]; } Sym; static HANDLE self;
static void sym_reset(Sym *s) { memset(s, 0, sizeof *s); s->s.SizeOfStruct = sizeof(SYMBOL_INFO); s->s.MaxNameLen = 255; }
static int start(void) { self = GetCurrentProcess(); SymSetOptions(SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS); return SymInitialize(self, "C:\\vp_no_dir", TRUE); }
static int mods, mod_exe; static BOOL CALLBACK on_mod(PCSTR n, DWORD64 b, PVOID c) { (void)n; (void)c; mods++; if (b == (DWORD64)(ULONG_PTR)GetModuleHandleA(NULL)) mod_exe++; return TRUE; }
static BOOL CALLBACK on_loaded(PCSTR n, DWORD64 b, ULONG z, PVOID c) { (void)c; if (!z || !n[0]) *(int *)c = 1; mods++; if (b == (DWORD64)(ULONG_PTR)GetModuleHandleA(NULL)) mod_exe++; return TRUE; }
static BOOL CALLBACK on_sym(PSYMBOL_INFO s, ULONG z, PVOID c) { (void)z; if (!strcmp(s->Name, (char *)c)) mods++; return TRUE; }

static void symbols(void) {
    Sym s; DWORD64 d = 9, k = (DWORD64)(ULONG_PTR)GetModuleHandleA("kernel32.dll"), f = (DWORD64)(ULONG_PTR)GetProcAddress((HMODULE)(ULONG_PTR)k, "GetTickCount64"); P_HR("options_default_has_deferred", SymGetOptions() & SYMOPT_DEFERRED_LOADS); P_NUM("init", start()); P_VAL("init_twice", SymInitialize(self, NULL, FALSE)); P_NUM("base", SymGetModuleBase64(self, f) == k); P_VAL("base_bad", SymGetModuleBase64(self, 0x1000)); sym_reset(&s); L_OK("from_addr", SymFromAddr(self, f, &d, &s.s)); P_STR("from_addr_name", s.s.Name); P_NUM("from_addr_disp", d); P_NUM("from_addr_base", s.s.ModBase == k); P_NUM("from_addr_len", s.s.NameLen); P_HR("from_addr_tag", s.s.Tag); sym_reset(&s); SymFromAddr(self, f + 1, &d, &s.s); P_NUM("from_addr_plus1", d); sym_reset(&s); P_VAL("from_bad_addr", SymFromAddr(self, 0x1000, &d, &s.s));
    sym_reset(&s); L_OK("from_name", SymFromName(self, "kernel32!GetTickCount64", &s.s)); P_NUM("from_name_addr", s.s.Address == f); sym_reset(&s); P_VAL("from_name_missing", SymFromName(self, "kernel32!VpNope", &s.s)); sym_reset(&s); L_OK("own", SymFromAddr(self, (DWORD64)(ULONG_PTR)GetProcAddress(GetModuleHandleA(NULL), "dbg_marker"), &d, &s.s)); P_STR("own_name", s.s.Name); P_NUM("own_calls", dbg_marker(2)); IMAGEHLP_LINE64 ln = { sizeof ln }; DWORD ld = 0; P_VAL("line_without_pdb", SymGetLineFromAddr64(self, f, &ld, &ln)); static char old[sizeof(IMAGEHLP_SYMBOL64) + 128]; IMAGEHLP_SYMBOL64 *o = (void *)old; o->SizeOfStruct = sizeof *o; o->MaxNameLength = 100; L_OK("old_api", SymGetSymFromAddr64(self, f, &d, o)); P_STR("old_api_name", o->Name);
    IMAGEHLP_MODULE64 m = { sizeof m }; L_OK("module_info", SymGetModuleInfo64(self, k, &m)); P_STR("module_name", CharLowerA(m.ModuleName)); P_NUM("module_base", m.BaseOfImage == k); P_NUM("module_size", m.ImageSize > 0); P_NUM("module_image", strlen(m.ImageName) > 8); m.SizeOfStruct = 5; P_VAL("module_bad_size", SymGetModuleInfo64(self, k, &m)); mods = mod_exe = 0; L_OK("enum_modules", SymEnumerateModules64(self, on_mod, NULL)); P_NUM("enum_modules_many", mods >= 4); P_NUM("enum_modules_exe", mod_exe); int odd = 0; mods = mod_exe = 0; L_OK("enum_loaded", EnumerateLoadedModules64(self, on_loaded, &odd)); P_NUM("enum_loaded_many", mods >= 4); P_NUM("enum_loaded_exe", mod_exe); P_NUM("enum_loaded_odd", odd); mods = 0; L_OK("enum_symbols", SymEnumSymbols(self, k, "GetTickCount*", on_sym, "GetTickCount64")); P_NUM("enum_symbols_hit", mods); L_OK("refresh", SymRefreshModuleList(self)); L_OK("cleanup", SymCleanup(self)); P_VAL("cleanup_twice", SymCleanup(self)); sym_reset(&s); P_VAL("after_cleanup", SymFromAddr(self, f, &d, &s.s));
}
static __declspec(noinline) int depth3(CONTEXT *out, DWORD64 *frames, int cap) { // đi lùi từ đây tới main
    CONTEXT c; STACKFRAME64 f = { 0 }; int n = 0; DWORD machine; RtlCaptureContext(&c); *out = c; f.AddrPC.Mode = f.AddrStack.Mode = f.AddrFrame.Mode = AddrModeFlat;
#ifdef _WIN64
    machine = IMAGE_FILE_MACHINE_AMD64; f.AddrPC.Offset = c.Rip; f.AddrStack.Offset = c.Rsp; f.AddrFrame.Offset = c.Rbp;
#else
    machine = IMAGE_FILE_MACHINE_I386; f.AddrPC.Offset = c.Eip; f.AddrStack.Offset = c.Esp; f.AddrFrame.Offset = c.Ebp;
#endif
    while (n < cap && StackWalk64(machine, GetCurrentProcess(), GetCurrentThread(), &f, &c, NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL) && f.AddrPC.Offset) frames[n++] = f.AddrPC.Offset; return n;
}
static __declspec(noinline) int depth2(CONTEXT *c, DWORD64 *f, int cap) { volatile int r = depth3(c, f, cap); return r; } static __declspec(noinline) int depth1(CONTEXT *c, DWORD64 *f, int cap) { volatile int r = depth2(c, f, cap); return r; }
static void stack(void) {
    CONTEXT c; DWORD64 f[64] = { 0 }; P_NUM("init", start()); int n = depth1(&c, f, 64), in_exe = 0; char last[64] = "", prev[64] = ""; for (int i = 0; i < n; i++) { HMODULE m = NULL; GetModuleHandleExA(6, (LPCSTR)(ULONG_PTR)f[i], &m); if (m == GetModuleHandleA(NULL)) in_exe++; strcpy(prev, last); strncpy(last, m == GetModuleHandleA(NULL) ? "(exe)" : l_modname(m), 63); }
#ifdef _WIN64
    P_NUM("frames_at_least_6", n >= 6); P_NUM("exe_frames_at_least_5", in_exe >= 5); P_STR("outermost", last); P_STR("next_outermost", prev); P_NUM("first_is_here", f[0] == c.Rip);
    void *raw[64]; USHORT k = RtlCaptureStackBackTrace(0, 62, raw, NULL); P_NUM("backtrace_same_tail", n > 0 && k > 0 && raw[k - 1] == (void *)(ULONG_PTR)f[n - 1]);
#else
    P_NUM("frames_at_least_1", n >= 1); P_NUM("first_is_here", f[0] == c.Eip); P_NUM("exe_frames_at_least_1", in_exe >= 1); (void)prev;
#endif
    SymCleanup(self);
}
static int check_dump(const char *path, int want_exception) { static BYTE b[4 << 20]; DWORD n = 0; HANDLE h = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); if (h == INVALID_HANDLE_VALUE) return -1; ReadFile(h, b, sizeof b, &n, NULL); CloseHandle(h); if (n < 32 || memcmp(b, "MDMP", 4)) return -2; MINIDUMP_DIRECTORY *d; void *s; ULONG z; int r = 0; static const int want[] = { ThreadListStream, ModuleListStream, SystemInfoStream, ExceptionStream, MiscInfoStream, MemoryListStream, UnloadedModuleListStream, HandleDataStream }; for (int i = 0; i < 8; i++) if (MiniDumpReadDumpStream(b, want[i], &d, &s, &z)) r |= 1 << i; (void)want_exception; return r; }
static void dump(void) { // mỗi bit một luồng dữ liệu
    char dir[1024], path[1024]; l_tmp(dir, sizeof dir, "dbghelp"); l_join(path, sizeof path, dir, "vp.dmp"); HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); L_OK("plain", MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), h, MiniDumpNormal, NULL, NULL, NULL)); CloseHandle(h); int r = check_dump(path, 0); P_NUM("plain_streams", r); EXCEPTION_RECORD er = { 0xc0000005 }; CONTEXT c; RtlCaptureContext(&c); EXCEPTION_POINTERS ep = { &er, &c }; MINIDUMP_EXCEPTION_INFORMATION ei = { GetCurrentThreadId(), &ep, FALSE }; h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); L_OK("exception", MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), h, MiniDumpWithHandleData | MiniDumpWithUnloadedModules, &ei, NULL, NULL)); CloseHandle(h); P_NUM("exception_streams", check_dump(path, 1)); P_VAL("bad_file", MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), INVALID_HANDLE_VALUE, MiniDumpNormal, NULL, NULL, NULL)); DeleteFileA(path); RemoveDirectoryA(dir); }
static void undecorate(void) {
    static const char *const v[] = { "?foo@@YAHH@Z", "?bar@Baz@@QEAAXPEBD@Z", "??0Baz@@QEAA@XZ", "??1Baz@@UEAA@XZ", "??2@YAPEAX_K@Z", "??_7type_info@@6B@", "plain_c", "_std@8", "?data@@3HA", "?get@?$vector@H@std@@QEBA_KXZ", "??4Baz@@QEAAAEAV0@AEBV0@@Z", "" }; for (int i = 0; i < 12; i++) { char o[512] = "", t[32]; DWORD n = UnDecorateSymbolName(v[i], o, sizeof o, UNDNAME_COMPLETE); _snprintf(t, sizeof t, "full_%d", i); P_STR(t, o); _snprintf(t, sizeof t, "full_len_%d", i); P_NUM(t, n); n = UnDecorateSymbolName(v[i], o, sizeof o, UNDNAME_NAME_ONLY); _snprintf(t, sizeof t, "name_%d", i); P_STR(t, n ? o : ""); }
}
PROBE_MAIN({ "symbols", symbols }, { "stack", stack }, { "dump", dump }, { "undecorate", undecorate })
