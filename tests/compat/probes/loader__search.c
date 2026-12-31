// Thứ tự thư mục khi tìm DLL. Mỗi thư mục có một DLL cùng tên nhưng hàm id trả về số khác nhau.
#include "probe.h"
#include "loader__pe.h"
static char root[1024], d1[1024], d2[1024], app[1024], old[1024], winpath[8192];
static char files[24][1024]; static int nfiles;
static void put(const char *dir, const char *name, DWORD id) { char p[1024]; l_join(p, sizeof p, dir, name); if (!pb_id_dll(p, id)) printf("#skip write_%s\n", name); if (nfiles < 24) strcpy(files[nfiles++], p); }
static int try_load(const char *name, DWORD flags) { HMODULE m = LoadLibraryExA(name, NULL, flags); int e = (int)GetLastError(), id = m ? l_id(m) : -e; if (m) FreeLibrary(m); return id; } // âm: mã lỗi
static void setup(void) {
    l_tmp(root, sizeof root, "search"); l_exedir(app, sizeof app); GetCurrentDirectoryA(sizeof old, old);
    l_join(d1, sizeof d1, root, "one\\"); l_join(d2, sizeof d2, root, "two\\"); CreateDirectoryA(d1, NULL); CreateDirectoryA(d2, NULL);
    GetEnvironmentVariableA("PATH", winpath, sizeof winpath);
    put(app, "loader__vpall.dll", 1); put(d1, "loader__vpall.dll", 2); put(d2, "loader__vpall.dll", 3);
    put(d1, "loader__vpdir.dll", 2); put(d2, "loader__vpdir.dll", 3);
    put(d1, "version.dll", 77); put(d1, "kernel32.dll", 78); put(d1, "loader__vp.dat", 5); put(d1, "loader__noext", 6); put(d1, "loader__dot.v1.dll", 7);
}
static void cleanup(void) { SetCurrentDirectoryA(old); SetDllDirectoryA(NULL); SetEnvironmentVariableA("PATH", winpath); for (int i = 0; i < nfiles; i++) DeleteFileA(files[i]); nfiles = 0; RemoveDirectoryA(d1); RemoveDirectoryA(d2); RemoveDirectoryA(root); }
static void setpath(const char *a, const char *b) { static char p[12000]; _snprintf(p, sizeof p, "%s;%s;%s", a, b, winpath); SetEnvironmentVariableA("PATH", p); }

static void order(void) {
    setup();
    P_NUM("nowhere", try_load("loader__vpdir.dll", 0));
    SetCurrentDirectoryA(d1);
    P_NUM("cwd", try_load("loader__vpdir.dll", 0)); P_NUM("app_before_cwd", try_load("loader__vpall.dll", 0));
    P_NUM("cwd_no_ext", try_load("loader__vpdir", 0)); P_NUM("dot_in_name_no_ext", try_load("loader__dot.v1", 0)); P_NUM("dot_in_name", try_load("loader__dot.v1.dll", 0));
    P_NUM("other_ext", try_load("loader__vp.dat", 0)); P_NUM("file_without_ext", try_load("loader__noext", 0)); P_NUM("file_without_ext_dot", try_load("loader__noext.", 0));
    P_NUM("cwd_dot_slash", try_load(".\\loader__vpdir.dll", 0)); P_NUM("cwd_dotdot", try_load("..\\two\\loader__vpdir.dll", 0)); P_NUM("cwd_fwd", try_load("../two/loader__vpdir.dll", 0));
    P_NUM("system_before_cwd", try_load("version.dll", 0) == 77); P_NUM("known_dll_from_cwd", try_load("kernel32.dll", 0) == 78);
    SetCurrentDirectoryA(old); setpath(d2, d1);
    P_NUM("path_order", try_load("loader__vpdir.dll", 0));
    SetCurrentDirectoryA(d1); P_NUM("cwd_before_path", try_load("loader__vpdir.dll", 0));
    L_OK("dlldir_empty", SetDllDirectoryA("")); P_NUM("dlldir_empty_no_cwd", try_load("loader__vpdir.dll", 0));
    SetEnvironmentVariableA("PATH", winpath); P_NUM("dlldir_empty_nowhere", try_load("loader__vpdir.dll", 0));
    L_OK("dlldir_set", SetDllDirectoryA(d2)); P_NUM("dlldir_before_cwd", try_load("loader__vpdir.dll", 0)); P_NUM("app_before_dlldir", try_load("loader__vpall.dll", 0));
    L_OK("dlldir_reset", SetDllDirectoryA(NULL)); P_NUM("dlldir_reset_cwd", try_load("loader__vpdir.dll", 0));
    cleanup();
}
static void flags(void) {
    char p[1024]; setup(); SetCurrentDirectoryA(d1); l_join(p, sizeof p, d2, "loader__vpdir.dll");
    P_NUM("full_path", try_load(p, 0)); P_NUM("altered_full", try_load(p, LOAD_WITH_ALTERED_SEARCH_PATH)); P_NUM("altered_name", try_load("loader__vpdir.dll", LOAD_WITH_ALTERED_SEARCH_PATH));
    P_NUM("search_app_only", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_APPLICATION_DIR)); P_NUM("search_default_ignores_cwd", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
    P_NUM("load_dir_full", try_load(p, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR)); P_NUM("load_dir_name", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32));
    P_NUM("safe_current", try_load("loader__vpdir.dll", 0x2000)); // LOAD_LIBRARY_SAFE_CURRENT_DIRS
    P_VAL("add_relative", AddDllDirectory(L"one") != NULL); P_VAL("add_missing", AddDllDirectory(L"C:\\vp_no_dir") != NULL); P_VAL("add_empty", AddDllDirectory(L"") != NULL);
    wchar_t w1[1024], w2[1024]; MultiByteToWideChar(CP_ACP, 0, d1, -1, w1, 1024); MultiByteToWideChar(CP_ACP, 0, d2, -1, w2, 1024);
    DLL_DIRECTORY_COOKIE c2 = AddDllDirectory(w2); L_OK("add", c2);
    P_NUM("user_dirs", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_USER_DIRS)); P_NUM("user_dirs_plain_ignored", try_load("loader__vpdir.dll", 0)); P_NUM("user_dirs_default", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
    SetDllDirectoryA(d1); P_NUM("user_dirs_has_setdlldir", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_USER_DIRS) > 0);
    L_OK("remove", RemoveDllDirectory(c2)); P_NUM("setdlldir_is_user_dir", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_USER_DIRS));
    SetDllDirectoryA(NULL); P_NUM("user_dirs_removed", try_load("loader__vpdir.dll", LOAD_LIBRARY_SEARCH_USER_DIRS));
    cleanup();
}
static void same_name(void) { // cùng tên ở hai thư mục: hai module riêng, còn gọi bằng tên trần thì lấy bản đã nạp
    char a[1024], b[1024], up[1024]; setup(); l_join(a, sizeof a, d1, "loader__vpdir.dll"); l_join(b, sizeof b, d2, "loader__vpdir.dll");
    HMODULE x = LoadLibraryA(a), y = LoadLibraryA(b), z = LoadLibraryA("loader__vpdir.dll");
    P_NUM("first", l_id(x)); P_NUM("second", l_id(y)); P_NUM("different", x != y); P_NUM("bare_name", l_id(z)); P_NUM("handle_by_path", GetModuleHandleA(b) == y); P_NUM("handle_by_name", l_id(GetModuleHandleA("loader__vpdir")));
    strcpy(up, a); CharUpperA(up); HMODULE u = LoadLibraryA(up); P_NUM("case_insensitive_path", u == x); if (u) FreeLibrary(u);
    P_NUM("delete_loaded", DeleteFileA(a) ? 0 : (int)GetLastError());
    char moved[1024]; l_join(moved, sizeof moved, d1, "moved.dll"); P_NUM("rename_loaded", MoveFileA(a, moved) ? 0 : (int)GetLastError());
    if (x) { char t[1024]; GetModuleFileNameA(x, t, sizeof t); P_STR("name_after_rename", l_base(t)); }
    if (z) FreeLibrary(z); if (x) FreeLibrary(x); if (y) FreeLibrary(y);
    L_OK("delete_after_free", DeleteFileA(moved)); cleanup();
}
static void proxy(void) { // mod và bản vá đặt DLL trùng tên DLL hệ thống cạnh EXE
    static const char *const n[] = { "dinput8.dll", "winmm.dll", "dxgi.dll", "d3d9.dll", "xinput1_3.dll", "ws2_32.dll", "shlwapi.dll" };
    char p[1024], t[64]; setup();
    for (int i = 0; i < 7; i++) {
        l_join(p, sizeof p, d1, n[i]); if (nfiles >= 24 || !pb_id_dll(p, 100 + i)) continue; strcpy(files[nfiles++], p);
        SetDllDirectoryA(d1); int bare_loaded = GetModuleHandleA(n[i]) != NULL;
        _snprintf(t, sizeof t, "%s_dlldir_wins", n[i]); if (bare_loaded) P_SKIP(t); else P_NUM(t, try_load(n[i], 0) == 100 + i);
        _snprintf(t, sizeof t, "%s_full_path", n[i]); P_NUM(t, try_load(p, 0));
        SetDllDirectoryA(NULL);
    }
    cleanup();
}
static void dll_directory(void) {
    char b[64]; wchar_t w[64]; SetDllDirectoryA(NULL);
    memset(b, 'x', 8); P_VAL("get_none", GetDllDirectoryA(sizeof b, b)); P_NUM("get_none_empty", b[0] == 0);
    L_OK("set", SetDllDirectoryA("C:\\Windows")); P_VAL("get_w", GetDllDirectoryW(64, w)); P_WSTR("get_w_text", w); P_VAL("get_size", GetDllDirectoryW(0, NULL)); P_VAL("get_small", GetDllDirectoryW(3, w));
    P_VAL("set_semicolon", SetDllDirectoryA("C:\\a;C:\\b")); SetDllDirectoryA(NULL);
    char s[MAX_PATH]; char *part = NULL;
    P_NUM("searchpath_kernel32", SearchPathA(NULL, "kernel32.dll", NULL, sizeof s, s, &part) > 0); P_STR("searchpath_part", part); P_NUM("searchpath_ext", SearchPathA(NULL, "kernel32", ".dll", sizeof s, s, &part) > 0);
    P_VAL("searchpath_missing", SearchPathA(NULL, "vp_no_such.dll", NULL, sizeof s, s, &part));
}
static void default_dirs(void) { // đổi luật tìm của cả tiến trình: để cuối
    setup(); SetCurrentDirectoryA(d1);
    P_VAL("bad_zero", SetDefaultDllDirectories(0)); P_VAL("bad_load_dir", SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR)); P_VAL("bad_bits", SetDefaultDllDirectories(0x10));
    L_OK("set", SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
    P_NUM("cwd_ignored", try_load("loader__vpdir.dll", 0)); P_NUM("app_found", try_load("loader__vpall.dll", 0)); setpath(d2, d1); P_NUM("path_ignored", try_load("loader__vpdir.dll", 0));
    wchar_t w[1024]; MultiByteToWideChar(CP_ACP, 0, d2, -1, w, 1024); AddDllDirectory(w); P_NUM("added_used", try_load("loader__vpdir.dll", 0));
    char p[1024]; l_join(p, sizeof p, d1, "loader__vpdir.dll"); P_NUM("full_path_ok", try_load(p, 0)); P_NUM("altered_still_ok", try_load(p, LOAD_WITH_ALTERED_SEARCH_PATH));
    cleanup();
}
PROBE_MAIN({ "order", order }, { "flags", flags }, { "same_name", same_name }, { "proxy", proxy }, { "dll_directory", dll_directory }, { "default_dirs", default_dirs })
