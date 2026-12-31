// GetProcAddress: tên, số, hoa thường, chuyển tiếp, dữ liệu; nhập tĩnh từ DLL cạnh EXE; hàm xuất của chính EXE
#include "probe.h"
#include "loader__pe.h"
#pragma comment(lib, "loader__export.lib")
__declspec(dllimport) int ex_plain(void); __declspec(dllimport) int ex_named_ord(void); __declspec(dllimport) int ex_ord(void); __declspec(dllimport) extern int ex_data; __declspec(dllimport) extern const char ex_text[]; __declspec(dllimport) int __stdcall ex_std(int, int);
__declspec(dllexport) int from_exe(void) { return 31; }
static int call(FARPROC f) { return f ? ((int (*)(void))f)() : -1; }
#define ORD(n) ((LPCSTR)(ULONG_PTR)(n))

static void statics(void) { P_NUM("plain", ex_plain()); P_NUM("by_ordinal", ex_ord()); P_NUM("named_ordinal", ex_named_ord()); P_NUM("data", ex_data); P_STR("text", ex_text); P_NUM("stdcall", ex_std(9, 4)); P_NUM("listed", GetModuleHandleA("loader__export.dll") != NULL); HMODULE m = GetModuleHandleA("loader__export.dll"); P_NUM("free_static", FreeLibrary(m) != 0); FreeLibrary(m); P_NUM("static_stays", GetModuleHandleA("loader__export.dll") == m); P_NUM("still_callable", ex_plain()); }
static void lookup(void) {
    HMODULE m = GetModuleHandleA("loader__export.dll"); if (!m) { P_SKIP("all"); return; }
    P_NUM("plain", call(GetProcAddress(m, "ex_plain"))); P_NUM("case_sensitive", call(GetProcAddress(m, "EX_PLAIN"))); P_VAL("wrong_case", GetProcAddress(m, "Ex_Plain") != NULL); P_NUM("alias", GetProcAddress(m, "ex_alias") == GetProcAddress(m, "ex_plain"));
    P_NUM("ordinal7", call(GetProcAddress(m, ORD(7)))); P_NUM("ordinal9", call(GetProcAddress(m, ORD(9)))); P_NUM("ordinal9_same", GetProcAddress(m, ORD(9)) == GetProcAddress(m, "ex_named_ord")); P_VAL("noname_by_name", GetProcAddress(m, "ex_ord") != NULL);
    P_VAL("ordinal0", GetProcAddress(m, ORD(0)) != NULL); P_VAL("ordinal_999", GetProcAddress(m, ORD(999)) != NULL); P_VAL("ordinal_65535", GetProcAddress(m, ORD(65535)) != NULL); P_VAL("missing", GetProcAddress(m, "ex_missing") != NULL); P_VAL("empty", GetProcAddress(m, "") != NULL); P_VAL("hash_name", GetProcAddress(m, "#7") != NULL);
    P_NUM("data", *(int *)GetProcAddress(m, "ex_data")); P_STR("text", (char *)GetProcAddress(m, "ex_text")); P_NUM("import_same_as_lookup", (FARPROC)&ex_data == GetProcAddress(m, "ex_data")); P_VAL("bad_module", GetProcAddress((HMODULE)(ULONG_PTR)0x12340000, "x") != NULL); P_NUM("null_module_exe", call(GetProcAddress(NULL, "from_exe"))); P_NUM("exe_export", call(GetProcAddress(GetModuleHandleA(NULL), "from_exe"))); P_VAL("exe_missing", GetProcAddress(GetModuleHandleA(NULL), "main_nope") != NULL);
}
static void forwards(void) {
    HMODULE m = GetModuleHandleA("loader__export.dll"), k = GetModuleHandleA("kernel32.dll"), n = GetModuleHandleA("ntdll.dll"); if (!m) { P_SKIP("all"); return; }
    P_NUM("kernel32", GetProcAddress(m, "ex_fwd") == GetProcAddress(k, "GetTickCount")); P_NUM("ntdll", GetProcAddress(m, "ex_fwd_nt") == GetProcAddress(n, "RtlGetLastWin32Error")); P_VAL("missing_func", GetProcAddress(m, "ex_fwd_missing") != NULL); P_VAL("missing_dll", GetProcAddress(m, "ex_fwd_missing_dll") != NULL);
    P_NUM("ordinal", GetProcAddress(m, "ex_fwd_ord") != NULL && GetProcAddress(m, "ex_fwd_ord") == GetProcAddress(LoadLibraryA("ws2_32.dll"), "WSAGetLastError")); P_NUM("apiset", GetProcAddress(m, "ex_fwd_apiset") != NULL);
    static const char *const pair[][2] = { { "HeapAlloc", "RtlAllocateHeap" }, { "HeapReAlloc", "RtlReAllocateHeap" }, { "HeapSize", "RtlSizeHeap" }, { "EnterCriticalSection", "RtlEnterCriticalSection" }, { "LeaveCriticalSection", "RtlLeaveCriticalSection" }, { "DeleteCriticalSection", "RtlDeleteCriticalSection" }, { "TryEnterCriticalSection", "RtlTryEnterCriticalSection" }, { "AcquireSRWLockExclusive", "RtlAcquireSRWLockExclusive" }, { "ReleaseSRWLockExclusive", "RtlReleaseSRWLockExclusive" }, { "WakeAllConditionVariable", "RtlWakeAllConditionVariable" }, { "InitializeSListHead", "RtlInitializeSListHead" }, { "AddVectoredExceptionHandler", "RtlAddVectoredExceptionHandler" }, { "EncodePointer", "RtlEncodePointer" }, { "ExitThread", "RtlExitUserThread" }, { "VerSetConditionMask", "VerSetConditionMask" } };
    for (int i = 0; i < 15; i++) { char t[96]; _snprintf(t, sizeof t, "same_%s", pair[i][0]); P_NUM(t, GetProcAddress(k, pair[i][0]) != NULL && GetProcAddress(k, pair[i][0]) == GetProcAddress(n, pair[i][1])); }
}
static DWORD out_id(const char *dll, const char *f) { char t[96]; HMODULE m = LoadLibraryA(dll), o = NULL; FARPROC p = m ? GetProcAddress(m, f) : NULL; _snprintf(t, sizeof t, "%s!%s", dll, f); t[95] = 0; if (p) GetModuleHandleExA(6, (LPCSTR)p, &o); P_STR(t, p ? l_modname(o) : "(missing)"); return p != NULL; }
static void owners(void) { // hàm nằm trong DLL nào sau khi chuyển tiếp: thư viện móc hàm dựa vào điều này
    static const char *const v[][2] = { { "kernel32.dll", "HeapAlloc" }, { "kernel32.dll", "Sleep" }, { "kernel32.dll", "CreateFileW" }, { "kernel32.dll", "VirtualProtect" }, { "kernel32.dll", "LoadLibraryA" }, { "kernel32.dll", "GetVersionExA" }, { "kernelbase.dll", "CreateFileW" }, { "kernelbase.dll", "LoadLibraryExW" }, { "user32.dll", "DefWindowProcA" }, { "user32.dll", "PeekMessageW" }, { "advapi32.dll", "RegOpenKeyExA" }, { "gdi32.dll", "BitBlt" }, { "ole32.dll", "CoCreateInstance" }, { "ole32.dll", "CoTaskMemFree" }, { "version.dll", "VerQueryValueA" }, { "psapi.dll", "GetModuleInformation" }, { "ws2_32.dll", "send" }, { "shlwapi.dll", "PathFileExistsA" }, { "winmm.dll", "timeGetTime" }, { "xinput1_4.dll", "XInputGetState" } };
    for (int i = 0; i < 20; i++) out_id(v[i][0], v[i][1]);
}
static void known_ordinals(void) { // số cố định mà phần mềm trung gian vẫn dùng
    HMODULE w = LoadLibraryA("ws2_32.dll"), x = LoadLibraryA("xinput1_4.dll"), c = LoadLibraryA("comctl32.dll"), o = LoadLibraryA("oleaut32.dll"), d = LoadLibraryA("dsound.dll");
    static const struct { int n; const char *f; } ws[] = { { 1, "accept" }, { 2, "bind" }, { 3, "closesocket" }, { 4, "connect" }, { 9, "htons" }, { 16, "recv" }, { 19, "send" }, { 23, "socket" }, { 52, "gethostbyname" }, { 111, "WSAGetLastError" }, { 115, "WSAStartup" }, { 116, "WSACleanup" }, { 151, "__WSAFDIsSet" } };
    static const struct { int n; const char *f; } ol[] = { { 2, "SysAllocString" }, { 6, "SysFreeString" }, { 7, "SysStringLen" }, { 8, "VariantInit" }, { 9, "VariantClear" }, { 12, "VariantChangeType" } }; char t[64];
    for (int i = 0; i < 13; i++) { _snprintf(t, sizeof t, "ws2_32_%d", ws[i].n); P_NUM(t, w && GetProcAddress(w, ORD(ws[i].n)) && GetProcAddress(w, ORD(ws[i].n)) == GetProcAddress(w, ws[i].f)); }
    for (int i = 0; i < 6; i++) { _snprintf(t, sizeof t, "oleaut32_%d", ol[i].n); P_NUM(t, o && GetProcAddress(o, ORD(ol[i].n)) && GetProcAddress(o, ORD(ol[i].n)) == GetProcAddress(o, ol[i].f)); }
    P_NUM("xinput_getstateex_100", x && GetProcAddress(x, ORD(100)) != NULL); P_NUM("xinput_getstate_2", x && GetProcAddress(x, ORD(2)) == GetProcAddress(x, "XInputGetState")); P_NUM("comctl32_17", c && GetProcAddress(c, ORD(17)) == GetProcAddress(c, "InitCommonControls")); P_NUM("dsound_1", d && GetProcAddress(d, ORD(1)) == GetProcAddress(d, "DirectSoundCreate")); P_NUM("dsound_11", d && GetProcAddress(d, ORD(11)) == GetProcAddress(d, "DirectSoundCreate8"));
}
PROBE_MAIN({ "statics", statics }, { "lookup", lookup }, { "forwards", forwards }, { "owners", owners }, { "known_ordinals", known_ordinals })
