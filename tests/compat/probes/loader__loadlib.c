// LoadLibrary, LoadLibraryEx, FreeLibrary, GetModuleHandle(Ex): tên, cờ, đếm lượt giữ, mã lỗi
#include "probe.h"
#include "loader__pe.h"
#define DLL "loader__loadlib.dll"
extern IMAGE_DOS_HEADER __ImageBase;
static char dllpath[1024];

static void names(void) {
    HMODULE k = GetModuleHandleA("kernel32.dll");
    P_NUM("handle_lower_nodll", GetModuleHandleA("kernel32") == k);
    P_NUM("handle_upper", GetModuleHandleA("KERNEL32.DLL") == k);
    P_NUM("handle_wide", GetModuleHandleW(L"Kernel32") == k);
    P_NUM("load_same_as_handle", LoadLibraryA("kernel32.dll") == k);
    P_NUM("null_is_exe", GetModuleHandleA(NULL) == (HMODULE)&__ImageBase);
    P_VAL("handle_trailing_dot", GetModuleHandleA("kernel32.") != NULL);
    P_VAL("handle_dll_trailing_dot", GetModuleHandleA("kernel32.dll.") != NULL);
    P_VAL("handle_trailing_space", GetModuleHandleA("kernel32.dll ") != NULL);
    P_VAL("handle_wrong_ext", GetModuleHandleA("kernel32.exe") != NULL);
    P_VAL("handle_empty", GetModuleHandleA("") != NULL);
    P_VAL("handle_missing", GetModuleHandleA("vp_no_such.dll") != NULL);
    P_VAL("handle_fwd_slash", GetModuleHandleA("dir/kernel32.dll") != NULL);
    char s[MAX_PATH]; GetSystemDirectoryA(s, sizeof s); strcat(s, "\\kernel32.dll");
    P_NUM("handle_full_path", GetModuleHandleA(s) == k);
    P_NUM("load_full_path", LoadLibraryA(s) == k);
    for (char *p = s; *p; p++) if (*p == '\\') *p = '/';
    P_NUM("load_full_path_fwd_slash", LoadLibraryA(s) == k);
    GetSystemDirectoryA(s, sizeof s); strcat(s, "\\..\\System32\\kernel32.dll");
    P_NUM("load_dotdot_path", LoadLibraryA(s) == k);
    GetWindowsDirectoryA(s, sizeof s); strcat(s, "\\kernel32.dll");
    P_VAL("handle_other_dir", GetModuleHandleA(s) != NULL);
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, sizeof exe);
    P_NUM("handle_exe_by_name", GetModuleHandleA(l_base(exe)) == GetModuleHandleA(NULL));
}
static void errors(void) {
    P_VAL("missing", LoadLibraryA("vp_no_such.dll") != NULL);
    P_VAL("missing_w", LoadLibraryW(L"vp_no_such.dll") != NULL);
    P_VAL("missing_dir", LoadLibraryA("C:\\vp_no_dir\\vp_no.dll") != NULL);
    P_VAL("missing_rel_dir", LoadLibraryA("vp_no_dir\\vp_no.dll") != NULL);
    P_VAL("missing_apiset", LoadLibraryA("api-ms-win-vp-nothing-l1-1-0.dll") != NULL);
    P_VAL("empty", LoadLibraryA("") != NULL);
    P_VAL("null", LoadLibraryA(NULL) != NULL);
    P_VAL("null_w", LoadLibraryW(NULL) != NULL);
    P_VAL("only_ext", LoadLibraryA(".dll") != NULL);
    P_VAL("directory", LoadLibraryA("C:\\Windows\\") != NULL);
    P_VAL("missing_datafile", LoadLibraryExA("vp_no_such.dll", NULL, LOAD_LIBRARY_AS_DATAFILE) != NULL);
    P_VAL("missing_image_resource", LoadLibraryExA("vp_no_such.dll", NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE) != NULL);
    P_VAL("missing_system32", LoadLibraryExA("vp_no_such.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32) != NULL);
    P_VAL("missing_altered", LoadLibraryExA("C:\\vp_no_dir\\vp_no.dll", NULL, LOAD_WITH_ALTERED_SEARCH_PATH) != NULL);
    P_VAL("bad_flags", LoadLibraryExA("kernel32.dll", NULL, 0x80000000u) != NULL);
    P_VAL("bad_reserved", LoadLibraryExA("kernel32.dll", (HANDLE)(ULONG_PTR)1, 0) != NULL);
    P_VAL("altered_plus_search", LoadLibraryExA("vp_no_such.dll", NULL, LOAD_WITH_ALTERED_SEARCH_PATH | LOAD_LIBRARY_SEARCH_SYSTEM32) != NULL);
    P_VAL("dll_dir_relative", LoadLibraryExA("vp_no_such.dll", NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR) != NULL);
    P_VAL("datafile_both", LoadLibraryExA("kernel32.dll", NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE) != NULL);
    P_VAL("free_null", FreeLibrary(NULL));
    P_VAL("free_bogus", FreeLibrary((HMODULE)(ULONG_PTR)0x12340000));
    P_VAL("packaged", LoadPackagedLibrary(L"kernel32.dll", 0) != NULL);
}
static void refs(void) {
    HMODULE a = LoadLibraryA(DLL), b, m = NULL;
    L_OK("load", a);
    if (!a) return;
    b = LoadLibraryA(DLL);
    P_NUM("second_same", a == b);
    P_NUM("by_full_path_same", LoadLibraryA(dllpath) == a);
    int (*count)(void) = (int (*)(void))GetProcAddress(a, "ll_count");
    P_NUM("count1", count ? count() : -1);
    L_OK("free1", FreeLibrary(a)); L_OK("free2", FreeLibrary(a));
    P_NUM("still_loaded", GetModuleHandleA(DLL) == a);
    L_OK("free3", FreeLibrary(a));
    P_VAL("gone", GetModuleHandleA(DLL) != NULL);
    P_VAL("free_after_gone", FreeLibrary(a));
    a = LoadLibraryA(DLL); count = a ? (int (*)(void))GetProcAddress(a, "ll_count") : NULL;
    P_NUM("fresh_data_after_reload", count ? count() : -1);
    // GetModuleHandleEx tăng lượt giữ, trừ khi UNCHANGED
    L_OK("ex_inc", GetModuleHandleExA(0, DLL, &m)); P_NUM("ex_inc_same", m == a);
    L_OK("ex_unchanged", GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, DLL, &m));
    L_OK("ex_free1", FreeLibrary(a)); P_NUM("ex_after1", GetModuleHandleA(DLL) != NULL);
    L_OK("ex_free2", FreeLibrary(a)); P_NUM("ex_after2", GetModuleHandleA(DLL) != NULL);
    a = LoadLibraryA(DLL);
    int *value = a ? (int *)GetProcAddress(a, "ll_value") : NULL;
    m = NULL; L_OK("ex_address_func", GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)GetProcAddress(a, "ll_add"), &m)); P_NUM("ex_address_func_same", m == a);
    m = NULL; L_OK("ex_address_data", GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)value, &m)); P_NUM("ex_address_data_same", m == a);
    P_NUM("data_export", value ? *value : -1);
    L_OK("ex_pin", GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, DLL, &m));
    for (int i = 0; i < 5; i++) FreeLibrary(a);
    P_NUM("pinned_survives", GetModuleHandleA(DLL) == a);
    P_NUM("pinned_free_ok", FreeLibrary(a) != 0);
}
static void handle_ex(void) {
    HMODULE m = (HMODULE)1; int local = 0;
    P_VAL("missing", GetModuleHandleExA(0, "vp_no_such.dll", &m)); P_NUM("missing_out", m != NULL);
    m = (HMODULE)1; P_VAL("bad_flags", GetModuleHandleExA(0x100, "kernel32.dll", &m)); P_NUM("bad_flags_out", m != NULL);
    m = (HMODULE)1; P_VAL("pin_and_unchanged", GetModuleHandleExA(3, "kernel32.dll", &m)); P_NUM("pin_and_unchanged_out", m != NULL);
    P_VAL("null_out", GetModuleHandleExA(0, "kernel32.dll", NULL));
    m = (HMODULE)1; P_VAL("stack_address", GetModuleHandleExA(4, (LPCSTR)&local, &m)); P_NUM("stack_address_out", m != NULL);
    m = (HMODULE)1; P_VAL("null_address", GetModuleHandleExA(4, NULL, &m)); P_NUM("null_address_out", m != NULL);
    m = NULL; L_OK("null_name", GetModuleHandleExA(0, NULL, &m)); P_NUM("null_name_exe", m == GetModuleHandleA(NULL));
    m = NULL; L_OK("base_as_address", GetModuleHandleExW(6, (LPCWSTR)GetModuleHandleA("ntdll"), &m)); P_NUM("base_as_address_same", m == GetModuleHandleA("ntdll"));
    m = NULL; L_OK("self_address", GetModuleHandleExW(6, (LPCWSTR)(ULONG_PTR)&handle_ex, &m)); P_NUM("self_address_exe", m == GetModuleHandleA(NULL));
}
static void datafile(void) {
    HMODULE d = LoadLibraryExA(dllpath, NULL, LOAD_LIBRARY_AS_DATAFILE);
    P_NUM("data_low_bits", (ULONG_PTR)d & 3);
    P_NUM("data_mz", d ? *(WORD *)((ULONG_PTR)d & ~(ULONG_PTR)3) == 0x5a4d : -1);
    P_VAL("data_not_in_list", GetModuleHandleA(DLL) != NULL);
    P_VAL("data_getproc", GetProcAddress(d, "ll_add") != NULL);
    char t[MAX_PATH]; P_VAL("data_filename", GetModuleFileNameA(d, t, sizeof t) != 0);
    L_OK("data_free", FreeLibrary(d));
    d = LoadLibraryExA(dllpath, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    P_NUM("image_low_bits", (ULONG_PTR)d & 3); L_OK("image_free", FreeLibrary(d));
    d = LoadLibraryExA(dllpath, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    P_NUM("image_data_low_bits", (ULONG_PTR)d & 3); L_OK("image_data_free", FreeLibrary(d));
    d = LoadLibraryExA(dllpath, NULL, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    P_NUM("exclusive_low_bits", (ULONG_PTR)d & 3);
    HANDLE f = CreateFileA(dllpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    P_NUM("exclusive_write_err", f == INVALID_HANDLE_VALUE ? (int)GetLastError() : 0); if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (d) FreeLibrary(d);
    // Đã nạp để chạy rồi thì mở kiểu dữ liệu trả về gì
    HMODULE run = LoadLibraryA(DLL); d = LoadLibraryExA(dllpath, NULL, LOAD_LIBRARY_AS_DATAFILE);
    P_NUM("data_when_loaded_same", d == run); P_NUM("data_when_loaded_bits", (ULONG_PTR)d & 3);
    if (d) FreeLibrary(d);
    P_NUM("loaded_still", GetModuleHandleA(DLL) == run);
    f = CreateFileA(dllpath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    P_NUM("loaded_write_err", f == INVALID_HANDLE_VALUE ? (int)GetLastError() : 0); if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    f = CreateFileA(dllpath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    P_NUM("loaded_read_ok", f != INVALID_HANDLE_VALUE); if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    if (run) FreeLibrary(run);
    d = LoadLibraryExA("kernel32.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    P_NUM("kernel32_data_same", d == GetModuleHandleA("kernel32.dll")); if (d) FreeLibrary(d);
    d = LoadLibraryExA(dllpath, NULL, DONT_RESOLVE_DLL_REFERENCES);
    L_OK("dont_resolve", d); P_NUM("dont_resolve_listed", GetModuleHandleA(DLL) == d);
    P_NUM("dont_resolve_getproc", d && GetProcAddress(d, "ll_add") != NULL); if (d) FreeLibrary(d);
    d = LoadLibraryExA(DLL, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32); P_VAL("app_dll_system32_only", d != NULL);
    d = LoadLibraryExA(DLL, NULL, LOAD_LIBRARY_SEARCH_APPLICATION_DIR); L_OK("app_dll_app_dir", d); if (d) FreeLibrary(d);
    d = LoadLibraryExA(DLL, NULL, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS); L_OK("app_dll_default_dirs", d); if (d) FreeLibrary(d);
    d = LoadLibraryExA(dllpath, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32); L_OK("app_dll_load_dir", d); if (d) FreeLibrary(d);
}
static void unload_system(void) { // DLL hệ thống ít dùng cũng phải gỡ được
    static const char *const n[] = { "xinput9_1_0.dll", "dsound.dll", "msacm32.dll" };
    for (int i = 0; i < 3; i++) {
        char t[64]; HMODULE before = GetModuleHandleA(n[i]), m = LoadLibraryA(n[i]);
        _snprintf(t, sizeof t, "%s_loaded_before", n[i]); P_NUM(t, before != NULL);
        _snprintf(t, sizeof t, "%s_load", n[i]); L_OK(t, m);
        if (m) FreeLibrary(m);
        _snprintf(t, sizeof t, "%s_after_free", n[i]); P_NUM(t, GetModuleHandleA(n[i]) != NULL);
    }
}
int main(int argc, char **argv) {
    static const P_Section s[] = { { "names", names }, { "errors", errors }, { "refs", refs }, { "handle_ex", handle_ex }, { "datafile", datafile }, { "unload_system", unload_system } };
    char dir[1024]; l_exedir(dir, sizeof dir); l_join(dllpath, sizeof dllpath, dir, DLL);
    return probe_main(argc, argv, s, 6);
}
