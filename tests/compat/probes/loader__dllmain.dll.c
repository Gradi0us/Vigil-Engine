// DLL đi kèm loader__dllmain: kể lại từng lần DllMain được gọi cho EXE qua hàm vp_log mà EXE xuất ra.
// Biến môi trường VP_DM chọn cách cư xử lúc nạp: fail, fail_err, nested, disable, thread
#include <windows.h>
#include <string.h>
typedef void (*Log)(HINSTANCE, DWORD, int);
static Log out; static HINSTANCE self; static int live = 1;
static DWORD WINAPI worker(void *p) { return *(int *)p == 1 ? 42 : 7; }
static HANDLE thread;
__declspec(dllexport) int dm_wait(void) { DWORD code = 0; if (!thread) return -1; WaitForSingleObject(thread, 5000); GetExitCodeThread(thread, &code); return (int)code; }
static DWORD WINAPI free_and_exit(void *p) { (void)p; FreeLibraryAndExitThread(self, 99); return 0; }
__declspec(dllexport) LPTHREAD_START_ROUTINE dm_free_and_exit(void) { return free_and_exit; }
BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void *reserved) {
    char mode[32] = "";
    if (reason == DLL_PROCESS_ATTACH) { self = h; out = (Log)GetProcAddress(GetModuleHandleA(NULL), "vp_log"); }
    if (out) out(h, reason, reserved != NULL);
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    GetEnvironmentVariableA("VP_DM", mode, sizeof mode);
    if (!strcmp(mode, "fail")) return FALSE;
    if (!strcmp(mode, "fail_err")) { SetLastError(1234); return FALSE; }
    if (!strcmp(mode, "disable")) DisableThreadLibraryCalls(h);
    if (!strcmp(mode, "nested")) { SetEnvironmentVariableA("VP_DM", NULL); LoadLibraryA("loader__dllmain_b.dll"); }
    if (!strcmp(mode, "thread")) thread = CreateThread(NULL, 0, worker, &live, 0, NULL);
    return TRUE;
}
