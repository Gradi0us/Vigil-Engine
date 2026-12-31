// Liệt kê module: psapi, toolhelp, GetModuleFileName với vùng đệm nhỏ, GetModuleInformation
#include "probe.h"
#include "loader__pe.h"
#include <psapi.h>
#include <tlhelp32.h>
#pragma comment(lib, "psapi.lib")

static void enum_psapi(void) {
    HMODULE m[512], a[2] = { 0 }; DWORD need = 0, need2 = 0; HANDLE p = GetCurrentProcess();
    L_OK("ok", EnumProcessModules(p, m, sizeof m, &need)); int n = need / sizeof *m; P_NUM("need_multiple", need % sizeof *m); P_NUM("at_least_4", n >= 4);
    P_NUM("first_exe", m[0] == GetModuleHandleA(NULL)); P_STR("second", l_modname(m[1])); P_STR("third", l_modname(m[2])); P_STR("fourth", l_modname(m[3]));
    int dup = 0, bad = 0; for (int i = 0; i < n && i < 512; i++) { for (int k = 0; k < i; k++) if (m[i] == m[k]) dup++; if (!m[i] || *(WORD *)m[i] != 0x5a4d) bad++; } P_NUM("duplicates", dup); P_NUM("bad", bad);
    P_NUM("small_ok", EnumProcessModules(p, a, sizeof *a, &need2) != 0); P_NUM("small_need_same", need2 == need); P_NUM("small_untouched", a[1] == NULL); P_NUM("zero_ok", EnumProcessModules(p, NULL, 0, &need2) != 0);
    P_NUM("ex_all", EnumProcessModulesEx(p, m, sizeof m, &need2, LIST_MODULES_ALL) != 0); P_NUM("ex_default", EnumProcessModulesEx(p, m, sizeof m, &need2, LIST_MODULES_DEFAULT) != 0);
#ifdef _WIN64
    need2 = 1; P_NUM("ex_32bit", EnumProcessModulesEx(p, m, sizeof m, &need2, LIST_MODULES_32BIT) != 0); P_NUM("ex_32bit_need", need2);
#endif
    P_VAL("bad_process", EnumProcessModules(NULL, m, sizeof m, &need2)); HMODULE x = LoadLibraryA("version.dll"); EnumProcessModules(p, m, sizeof m, &need2); int seen = 0; for (int i = 0; i < (int)(need2 / sizeof *m); i++) if (m[i] == x) seen++; P_NUM("new_seen_once", seen);
}
static void info(void) {
    HANDLE p = GetCurrentProcess(); MODULEINFO i = { 0 }; HMODULE e = GetModuleHandleA(NULL); char t[MAX_PATH]; wchar_t w[MAX_PATH];
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)e + ((IMAGE_DOS_HEADER *)e)->e_lfanew);
    L_OK("ok", GetModuleInformation(p, e, &i, sizeof i)); P_NUM("base", i.lpBaseOfDll == e); P_NUM("size", i.SizeOfImage == nt->OptionalHeader.SizeOfImage); P_NUM("entry", (BYTE *)i.EntryPoint == (BYTE *)e + nt->OptionalHeader.AddressOfEntryPoint);
    P_VAL("small", GetModuleInformation(p, e, &i, 4)); P_VAL("bogus", GetModuleInformation(p, (HMODULE)(ULONG_PTR)0x12340000, &i, sizeof i)); P_NUM("null_module", GetModuleInformation(p, NULL, &i, sizeof i) != 0);
    HMODULE k = GetModuleHandleA("kernel32.dll"); P_NUM("kernel32_ok", GetModuleInformation(p, k, &i, sizeof i) != 0); P_NUM("kernel32_entry", i.EntryPoint != NULL); P_NUM("kernel32_size_hdr", i.SizeOfImage == ((IMAGE_NT_HEADERS *)((BYTE *)k + ((IMAGE_DOS_HEADER *)k)->e_lfanew))->OptionalHeader.SizeOfImage); P_NUM("kernel32_over_256k", i.SizeOfImage > 0x40000);
    DWORD n = GetModuleBaseNameA(p, k, t, sizeof t); P_NUM("basename_len", n); CharLowerA(t); P_STR("basename", t); P_NUM("basename_small", GetModuleBaseNameA(p, k, t, 5)); P_NUM("filename_ex", GetModuleFileNameExA(p, NULL, t, sizeof t) > 0); P_VAL("basename_bogus", GetModuleBaseNameA(p, (HMODULE)(ULONG_PTR)0x12340000, t, sizeof t));
    n = GetMappedFileNameW(p, k, w, MAX_PATH); P_NUM("mapped_device_path", n > 8 && !wcsncmp(w, L"\\Device\\", 8)); P_VAL("mapped_heap", GetMappedFileNameW(p, malloc(16), w, MAX_PATH) != 0); n = GetProcessImageFileNameW(p, w, MAX_PATH); P_NUM("image_device_path", n > 8 && !wcsncmp(w, L"\\Device\\", 8)); n = MAX_PATH; P_NUM("full_name", QueryFullProcessImageNameA(p, 0, t, &n) != 0); P_NUM("full_name_len", n == strlen(t)); char g[MAX_PATH]; GetModuleFileNameA(NULL, g, sizeof g); P_NUM("full_name_same", !_stricmp(g, t)); n = 3; P_VAL("full_name_small", QueryFullProcessImageNameA(p, 0, t, &n));
}
static void filename(void) {
    char s[1024], t[1024]; wchar_t w[1024]; HMODULE k = GetModuleHandleA("kernel32.dll"); DWORD n = GetModuleFileNameA(k, s, sizeof s); GetModuleFileNameW(k, w, 1024);
    P_NUM("len", n == strlen(s)); P_NUM("full_path", s[1] == ':' && s[2] == '\\'); { char l[1024]; strcpy(l, s); CharLowerA(l); P_NUM("in_system", strstr(l, "\\kernel32.dll") != NULL && (strstr(l, "\\system32\\") || strstr(l, "\\syswow64\\"))); } P_STR("case", l_base(s));
    P_VAL("exact_plus_nul", GetModuleFileNameA(k, t, n + 1) == n);
    memset(t, 'x', sizeof t); P_NUM("one_short", GetModuleFileNameA(k, t, n) == n); P_NUM("one_short_err", GetLastError()); P_NUM("one_short_nul", t[n - 1] == 0); P_NUM("one_short_next_untouched", t[n] == 'x');
    memset(t, 'x', sizeof t); P_VAL("cap4", GetModuleFileNameA(k, t, 4)); P_NUM("cap4_nul", t[3] == 0); P_NUM("cap4_prefix", !memcmp(t, s, 3)); memset(t, 'x', 8); P_VAL("cap1", GetModuleFileNameA(k, t, 1)); P_NUM("cap1_nul", t[0] == 0); memset(t, 'x', 8); P_VAL("cap0", GetModuleFileNameA(k, t, 0)); P_NUM("cap0_untouched", t[0] == 'x');
    wchar_t v[16]; wmemset(v, 'x', 16); P_VAL("w_cap4", GetModuleFileNameW(k, v, 4)); P_NUM("w_cap4_nul", v[3] == 0); P_NUM("w_cap4_next", v[4] == 'x'); P_VAL("w_cap0", GetModuleFileNameW(k, v, 0)); P_VAL("bogus", GetModuleFileNameA((HMODULE)(ULONG_PTR)0x12340000, t, sizeof t)); L_OK("exe", GetModuleFileNameA(NULL, t, sizeof t)); P_STR("exe_name", l_base(t)); P_VAL("exe_err", GetModuleFileNameA(NULL, t, sizeof t) > 0);
}
static void toolhelp(void) {
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0); MODULEENTRY32W e = { sizeof e }; P_NUM("ok", h != INVALID_HANDLE_VALUE); if (h == INVALID_HANDLE_VALUE) return;
    P_NUM("first", Module32FirstW(h, &e) != 0); P_NUM("first_exe", e.hModule == GetModuleHandleA(NULL)); P_NUM("base_same", (HMODULE)e.modBaseAddr == e.hModule); P_NUM("pid", e.th32ProcessID == GetCurrentProcessId()); P_NUM("mid", e.th32ModuleID); P_NUM("size_field", e.dwSize == sizeof e); P_NUM("usage_exe", e.GlblcntUsage); 
    static wchar_t full[MAX_PATH]; GetModuleFileNameW(NULL, full, MAX_PATH); P_NUM("path_same", !_wcsicmp(full, e.szExePath)); int n = 1, k32 = 0; char order[3][64] = { "", "", "" }; while (Module32NextW(h, &e)) { if (n < 4) { _snprintf(order[n - 1], 64, "%S", e.szModule); CharLowerA(order[n - 1]); } if (!_wcsicmp(e.szModule, L"kernel32.dll")) k32++; n++; } P_NUM("end_err", GetLastError()); P_STR("order1", order[0]); P_STR("order2", order[1]); P_STR("order3", order[2]); P_NUM("kernel32_once", k32);
    HMODULE m[512]; DWORD need = 0; EnumProcessModules(GetCurrentProcess(), m, sizeof m, &need); P_NUM("count_same_as_psapi", n == (int)(need / sizeof *m)); HMODULE x = LoadLibraryA("xinput9_1_0.dll"); int late = 0; e.dwSize = sizeof e; if (Module32FirstW(h, &e)) do if (x && e.hModule == x) late++; while (Module32NextW(h, &e)); P_NUM("snapshot_is_frozen", late == 0); if (x) FreeLibrary(x);
    e.dwSize = 10; P_VAL("bad_size", Module32FirstW(h, &e)); CloseHandle(h); P_NUM("bad_pid", CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0xfffffff0) == INVALID_HANDLE_VALUE); P_NUM("bad_pid_err", GetLastError()); h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); e.dwSize = sizeof e; P_VAL("module_on_process_snap", Module32FirstW(h, &e)); if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}
PROBE_MAIN({ "enum_psapi", enum_psapi }, { "info", info }, { "filename", filename }, { "toolhelp", toolhelp })
