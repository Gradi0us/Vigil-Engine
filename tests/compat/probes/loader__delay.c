// LINK: /DELAYLOAD:loader__delay.dll /DELAYLOAD:winmm.dll /DELAYLOAD:version.dll /DELAY:UNLOAD delayimp.lib
// Nhập trễ: nạp ở lần gọi đầu, hàm móc, thiếu hàm, thiếu DLL, gỡ rồi nạp lại
#include "probe.h"
#include "loader__pe.h"
#include <delayimp.h>
#include <mmsystem.h>
#pragma comment(lib, "loader__delay.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "version.lib")
__declspec(dllimport) int dl_mul(int, int);
__declspec(dllimport) int dl_attached(void);
__declspec(dllimport) int dl_other(void);
static char seen[2048]; static int redirect, fail_kind; static int dead(void) { return -77; }
static FARPROC WINAPI notify(unsigned what, PDelayLoadInfo i) {
    char w[128]; if (_stricmp(i->szDll, "loader__delay.dll")) return NULL;
    _snprintf(w, sizeof w, "%s%s%s ", what == dliStartProcessing ? "start" : what == dliNotePreLoadLibrary ? "preload" : what == dliNotePreGetProcAddress ? "preproc:" : what == dliNoteEndProcessing ? "end:" : "?",
        what == dliNotePreGetProcAddress || what == dliNoteEndProcessing ? i->dlp.fImportByName ? i->dlp.szProcName : "#" : "", what == dliNoteEndProcessing && !i->hmodCur ? "(nomod)" : ""); w[127] = 0;
    if (strlen(seen) + 130 < sizeof seen) strcat(seen, w);
    if (redirect && what == dliNotePreLoadLibrary) return (FARPROC)GetModuleHandleA("kernel32.dll"); // không có hàm cần: buộc hỏng
    return NULL;
}
static FARPROC WINAPI failed(unsigned what, PDelayLoadInfo i) {
    char w[128]; _snprintf(w, sizeof w, "%s:%lu ", what == dliFailGetProc ? "failproc" : what == dliFailLoadLib ? "faillib" : "?", (unsigned long)i->dwLastError); w[127] = 0; strcat(seen, w);
    return fail_kind ? (FARPROC)dead : NULL;
}
const PfnDliHook __pfnDliNotifyHook2 = notify;
const PfnDliHook __pfnDliFailureHook2 = failed;
static void show(const char *n) { P_STR(n, seen); seen[0] = 0; }

static void missing(void) {
    DWORD code = 0; ULONG_PTR n = 0; redirect = 1;
    __try { P_NUM("call", dl_other()); } __except (code = GetExceptionCode(), n = GetExceptionInformation()->ExceptionRecord->NumberParameters, EXCEPTION_EXECUTE_HANDLER) { P_HR("exception", code); P_NUM("params", n); }
    show("hooks"); fail_kind = 1; __try { P_NUM("hook_supplies", dl_other()); } __except (EXCEPTION_EXECUTE_HANDLER) { P_HR("hook_exception", GetExceptionCode()); } show("hooks2"); redirect = fail_kind = 0;
    P_HR("load_all_missing_dll", __HrLoadAllImportsForDll("vp_no_such.dll"));
}
static void own(void) {
    L_OK("reset", __FUnloadDelayLoadedDLL2("loader__delay.dll") || 1);
    seen[0] = 0; P_NUM("not_loaded_yet", GetModuleHandleA("loader__delay.dll") == NULL); P_NUM("first_call", dl_mul(6, 7)); show("first_hooks"); P_NUM("loaded_now", GetModuleHandleA("loader__delay.dll") != NULL);
    P_NUM("attached", dl_attached()); show("second_hooks"); P_NUM("again", dl_mul(3, 5)); show("again_hooks");
    P_NUM("unload", __FUnloadDelayLoadedDLL2("loader__delay.dll")); P_NUM("unloaded", GetModuleHandleA("loader__delay.dll") == NULL); show("unload_hooks"); P_NUM("call_after_unload", dl_mul(2, 9)); P_NUM("loaded_again", GetModuleHandleA("loader__delay.dll") != NULL); seen[0] = 0;
    P_HR("load_all", __HrLoadAllImportsForDll("loader__delay.dll")); P_NUM("unload_unknown", __FUnloadDelayLoadedDLL2("vp_no_such.dll")); P_NUM("other", dl_other());
}
static void system_dlls(void) {
    P_NUM("winmm_before", GetModuleHandleA("winmm.dll") != NULL); P_NUM("timeGetTime", timeGetTime() > 0); P_NUM("winmm_after", GetModuleHandleA("winmm.dll") != NULL);
    P_NUM("timeBeginPeriod", timeBeginPeriod(1)); P_NUM("timeEndPeriod", timeEndPeriod(1)); P_NUM("version_before", GetModuleHandleA("version.dll") != NULL); DWORD h; P_NUM("version_size", GetFileVersionInfoSizeA("kernel32.dll", &h) > 0); P_NUM("version_after", GetModuleHandleA("version.dll") != NULL);
    P_NUM("winmm_unload", __FUnloadDelayLoadedDLL2("winmm.dll")); P_NUM("winmm_unloaded", GetModuleHandleA("winmm.dll") == NULL);
}
static void directory(void) { // bảng nhập trễ trong EXE
    BYTE *b = (BYTE *)GetModuleHandleA(NULL); IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew); IMAGE_DATA_DIRECTORY d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT]; int n = 0;
    P_NUM("present", d.VirtualAddress != 0); if (!d.VirtualAddress) return;
    for (ImgDelayDescr *i = (ImgDelayDescr *)(b + d.VirtualAddress); i->rvaDLLName; i++, n++) if (!_stricmp((char *)b + i->rvaDLLName, "loader__delay.dll")) { P_NUM("attrs", i->grAttrs); P_NUM("has_unload_table", i->rvaUnloadIAT != 0); } P_NUM("count", n);
}
PROBE_MAIN({ "missing", missing }, { "own", own }, { "system_dlls", system_dlls }, { "directory", directory })
