/* Test only within Vigil's private software driver host. No install on Windows. */
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <string.h>

static int failed;
static void check(const char *name, int ok, DWORD error) {
    if (!ok) failed++;
    printf("%s %s error=%lu\n", name, ok ? "PASS" : "FAIL", ok ? 0UL : error);
}
#define CHECK(name, expr) do { int good = !!(expr); check(name, good, GetLastError()); } while(0)

static void test_cancel(void) {
    HANDLE h = CreateFileA("\\\\.\\VigilWdk16", GENERIC_READ, 3, NULL,
                           OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    CHECK("async_open", h != INVALID_HANDLE_VALUE);
    if (h == INVALID_HANDLE_VALUE) return;
    HANDLE port = CreateIoCompletionPort(h, NULL, 17, 0);
    CHECK("async_port", port != NULL);
    if (port) {
        OVERLAPPED ov = {0}, *done = NULL;
        DWORD n = 0;
        ULONG_PTR key = 0;
        BOOL ok = DeviceIoControl(h, CTL_CODE(FILE_DEVICE_UNKNOWN, 0x841, METHOD_BUFFERED, FILE_READ_ACCESS),
                                  NULL, 0, NULL, 0, &n, &ov);
        BOOL pending = !ok && GetLastError() == ERROR_IO_PENDING;
        CHECK("async_pending", pending);
        if (pending) {
            CHECK("cancel", CancelIoEx(h, &ov));
            ok = GetQueuedCompletionStatus(port, &n, &key, &done, 4000);
            CHECK("cancel_packet", !ok && GetLastError() == ERROR_OPERATION_ABORTED &&
                  done == &ov && n == 0 && key == 17);
            if (done != &ov) ExitProcess(67); /* don't reuse an outstanding OVERLAPPED */
            CHECK("cancel_once", !GetQueuedCompletionStatus(port, &n, &key, &done, 100)
                  && GetLastError() == WAIT_TIMEOUT && !done);
        }
        CloseHandle(port);
    }
    CloseHandle(h);
}

int main(int argc, char **argv) {
    char path[MAX_PATH];
    if (argc != 2 || strcmp(argv[1], "--vigil-lab") != 0) return 64;
    DWORD length = GetModuleFileNameA(NULL, path, MAX_PATH);
    if (!length || length >= MAX_PATH - 12) return 65;
    char *tail = strrchr(path, '\\');
    if (!tail) return 66;
    memcpy(tail + 1, "vgwdk.sys", sizeof("vgwdk.sys"));
    SC_HANDLE manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    CHECK("open_scm", manager);
    if (!manager) return 1;
    SC_HANDLE svc = CreateServiceA(manager, "VigilWdk16", NULL, SERVICE_ALL_ACCESS,
        SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
        path, NULL, NULL, NULL, NULL, NULL);
    CHECK("create_service", svc);
    if (svc) {
        BOOL started = StartServiceA(svc, 0, NULL);
        CHECK("start_service", started);
        if (started) {
            HANDLE h = CreateFileA("\\\\.\\VigilWdk16", GENERIC_READ, 3, NULL,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            CHECK("open_device", h != INVALID_HANDLE_VALUE);
            if (h != INVALID_HANDLE_VALUE) {
                DWORD token = 0, n = 0;
                DWORD code = CTL_CODE(FILE_DEVICE_UNKNOWN, 0x840, METHOD_BUFFERED, FILE_READ_ACCESS);
                CHECK("read_marker", DeviceIoControl(h, code, NULL, 0, &token, sizeof token, &n, NULL)
                      && n == sizeof token && token == 0x1633ABCDu);
                CHECK("short_buffer", !DeviceIoControl(h, code, NULL, 0, &token, 1, &n, NULL)
                      && GetLastError() == ERROR_INSUFFICIENT_BUFFER);
                CloseHandle(h);
            }
            test_cancel();
            SERVICE_STATUS state = {0};
            CHECK("stop", ControlService(svc, SERVICE_CONTROL_STOP, &state));
            for (int i = 0; i < 200 && QueryServiceStatus(svc, &state) && state.dwCurrentState != SERVICE_STOPPED; i++) Sleep(20);
            CHECK("unloaded", QueryServiceStatus(svc, &state) && state.dwCurrentState == SERVICE_STOPPED && !state.dwWin32ExitCode);
        }
        CHECK("delete", DeleteService(svc));
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(manager);
    puts(failed ? "WDK FAIL" : "WDK PASS");
    return failed != 0;
}
