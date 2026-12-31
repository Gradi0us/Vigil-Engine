// DllMain: thứ tự, lý do, tham số thứ ba, luồng, từ chối nạp, nạp lồng nhau, lúc tiến trình thoát
#include "probe.h"
#include "loader__pe.h"
static char log_text[4096], apath[1024], bpath[1024], exit_file[1024];
static DWORD main_tid, watch_tid;
// Mỗi lần gọi thành một từ: <DLL><việc><luồng><reserved>. Luồng lạ (của bộ nạp hệ thống) không ghi.
__declspec(dllexport) void vp_log(HINSTANCE h, DWORD reason, int reserved) {
    DWORD t = GetCurrentThreadId(); char w[16], n[1024];
    if (t != main_tid && t != watch_tid) return;
    GetModuleFileNameA(h, n, sizeof n); char *dot = strrchr(n, '.');
    _snprintf(w, sizeof w, "%c%s%c%d ", dot && dot[-1] == 'b' ? 'B' : 'A', reason == 1 ? "attach" : reason == 2 ? "tattach" : reason == 3 ? "tdetach" : reason == 0 ? "detach" : "?", t == main_tid ? 'M' : 'W', reserved); w[15] = 0;
    if (exit_file[0]) { HANDLE f = CreateFileA(exit_file, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, 0, NULL); DWORD k; WriteFile(f, w, (DWORD)strlen(w), &k, NULL); CloseHandle(f); }
    else if (strlen(log_text) + 20 < sizeof log_text) strcat(log_text, w);
}
static void show(const char *name) { P_STR(name, log_text); log_text[0] = 0; }
static DWORD WINAPI nop(void *p) { return (DWORD)(ULONG_PTR)p; }
static DWORD run_thread(LPTHREAD_START_ROUTINE f, void *p) {
    DWORD code = 0; HANDLE t = CreateThread(NULL, 0, f, p, CREATE_SUSPENDED, &watch_tid);
    ResumeThread(t); if (WaitForSingleObject(t, 5000)) code = 0xdead; else GetExitCodeThread(t, &code); CloseHandle(t); watch_tid = 0; return code;
}
static void mode(const char *m) { SetEnvironmentVariableA("VP_DM", m); }

static void basic(void) {
    mode(NULL); log_text[0] = 0;
    HMODULE a = LoadLibraryA(apath); L_OK("load", a); show("attach");
    HMODULE a2 = LoadLibraryA(apath); show("second_load"); FreeLibrary(a2); show("first_free"); FreeLibrary(a); show("last_free");
    a = LoadLibraryA(apath); FreeLibrary(a); show("reload");
    a = LoadLibraryExA(apath, NULL, DONT_RESOLVE_DLL_REFERENCES); show("dont_resolve"); if (a) FreeLibrary(a); show("dont_resolve_free");
    a = LoadLibraryExA(apath, NULL, LOAD_LIBRARY_AS_DATAFILE); if (a) FreeLibrary(a); show("datafile");
}
static void refuse(void) {
    log_text[0] = 0; mode("fail"); HMODULE m = LoadLibraryA(apath); P_NUM("false_err", m ? 0 : (int)GetLastError()); show("false_calls"); P_NUM("false_listed", GetModuleHandleA(l_base(apath)) != NULL);
    mode("fail_err"); m = LoadLibraryA(apath); P_NUM("false_seterr", m ? 0 : (int)GetLastError()); log_text[0] = 0;
    mode(NULL); m = LoadLibraryA(apath); L_OK("retry_after_refuse", m); show("retry_calls"); if (m) FreeLibrary(m); log_text[0] = 0;
}
static void threads(void) {
    mode(NULL); log_text[0] = 0;
    HMODULE a = LoadLibraryA(apath), b = LoadLibraryA(bpath); show("load_two");
    P_NUM("thread_code", run_thread(nop, (void *)5)); show("thread_two");
    P_NUM("disable", DisableThreadLibraryCalls(b)); run_thread(nop, 0); show("thread_b_disabled");
    P_VAL("disable_null", DisableThreadLibraryCalls(NULL)); P_VAL("disable_bogus", DisableThreadLibraryCalls((HMODULE)(ULONG_PTR)0x12340000));
    if (a) FreeLibrary(a); if (b) FreeLibrary(b); show("free_ab");
    mode("disable"); a = LoadLibraryA(apath); run_thread(nop, 0); if (a) FreeLibrary(a); show("disabled_in_attach");
    mode("thread"); a = LoadLibraryA(apath); int (*wait)(void) = a ? (int (*)(void))GetProcAddress(a, "dm_wait") : NULL; P_NUM("thread_from_dllmain", wait ? wait() : -1); if (a) FreeLibrary(a); log_text[0] = 0;
    mode(NULL); a = LoadLibraryA(apath); log_text[0] = 0;
    LPTHREAD_START_ROUTINE (*get)(void) = a ? (LPTHREAD_START_ROUTINE (*)(void))GetProcAddress(a, "dm_free_and_exit") : NULL, f = get ? get() : NULL;
    if (f) { P_NUM("free_and_exit_code", run_thread(f, NULL)); show("free_and_exit_calls"); P_NUM("free_and_exit_gone", GetModuleHandleA(l_base(apath)) == NULL); }
}
static void nested(void) {
    log_text[0] = 0; mode("nested"); HMODULE a = LoadLibraryA(apath); show("calls"); HMODULE b = GetModuleHandleA("loader__dllmain_b.dll"); P_NUM("inner_loaded", b != NULL);
    run_thread(nop, 0); show("thread_order"); if (a) FreeLibrary(a); show("free_outer"); if (b) FreeLibrary(b); show("free_inner"); mode(NULL);
}
static DWORD WINAPI loader_thread(void *p) { HMODULE m = LoadLibraryA(apath); (void)p; if (m) FreeLibrary(m); return m != NULL; }
static void from_thread(void) { mode(NULL); log_text[0] = 0; P_NUM("ok", run_thread(loader_thread, NULL)); show("calls"); }
static DWORD WINAPI sleeper(void *p) { (void)p; Sleep(20000); return 0; }
static int child(const char *how, const char *file) {
    strcpy(exit_file, file); mode(NULL);
    HMODULE a = LoadLibraryA(apath), b = LoadLibraryA(bpath); DWORD id;
    if (!strcmp(how, "live")) { HANDLE t = CreateThread(NULL, 0, sleeper, NULL, CREATE_SUSPENDED, &id); watch_tid = id; ResumeThread(t); Sleep(200); return 3; }
    if (!strcmp(how, "exitprocess")) ExitProcess(4);
    if (!strcmp(how, "terminate")) TerminateProcess(GetCurrentProcess(), 5);
    if (!strcmp(how, "free")) { FreeLibrary(b); FreeLibrary(a); return 6; }
    return 2;
}
static void at_exit(void) {
    static const char *const how[] = { "return", "exitprocess", "terminate", "free", "live" };
    char exe[1024], cmd[4096], dir[1024], file[1024], text[2048], t[64]; GetModuleFileNameA(NULL, exe, sizeof exe); l_tmp(dir, sizeof dir, "dllmain"); l_join(file, sizeof file, dir, "exit.txt");
    for (int i = 0; i < 5; i++) {
        STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; DWORD code = 0, n = 0; DeleteFileA(file);
        _snprintf(cmd, sizeof cmd, "\"%s\" child_exit %s \"%s\"", exe, how[i], file);
        if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { P_SKIP(how[i]); continue; }
        if (WaitForSingleObject(pi.hProcess, 8000)) TerminateProcess(pi.hProcess, 0xdead); WaitForSingleObject(pi.hProcess, 1000); GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        HANDLE f = CreateFileA(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f != INVALID_HANDLE_VALUE) { ReadFile(f, text, sizeof text - 1, &n, NULL); CloseHandle(f); } text[n] = 0;
        _snprintf(t, sizeof t, "%s_code", how[i]); P_NUM(t, code); _snprintf(t, sizeof t, "%s_calls", how[i]); P_STR(t, text);
    }
    DeleteFileA(file); RemoveDirectoryA(dir);
}
int main(int argc, char **argv) {
    static const P_Section s[] = { { "basic", basic }, { "refuse", refuse }, { "threads", threads }, { "nested", nested }, { "from_thread", from_thread }, { "at_exit", at_exit } };
    char dir[1024]; main_tid = GetCurrentThreadId(); l_exedir(dir, sizeof dir); l_join(apath, sizeof apath, dir, "loader__dllmain.dll"); l_join(bpath, sizeof bpath, dir, "loader__dllmain_b.dll");
    if (argc > 3 && !strcmp(argv[1], "child_exit")) return child(argv[2], argv[3]);
    CopyFileA(apath, bpath, FALSE); // cùng một DLL dưới tên thứ hai
    int r = probe_main(argc, argv, s, 6);
    DeleteFileA(bpath); return r;
}
