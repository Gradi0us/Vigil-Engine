// Thử driver .sys thật (guest/driver/mau.c) qua đúng đường chương trình dùng: CreateService, StartService, CreateFile, DeviceIoControl, ReadFile...
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winioctl.h>
#include <winternl.h>
#include <psapi.h>
#include <stdio.h>
#include <string.h>
#include "driver/mau.h"

static int total, bad;
static void check(int ok, const char *name, int line) { DWORD e = GetLastError(); total++; if (!ok) { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); } }
#define T(name, cond) check(!!(cond), name, __LINE__)
#define FAILS(name, call, e) do { SetLastError(0); int r = !!(call); T(name, !r && GetLastError() == (e)); } while (0)
static SC_HANDLE scm; static char dir[1024];
static SC_HANDLE make(const char *name, const char *file, DWORD start) {
    char path[1200]; snprintf(path, sizeof path, "%s\\%s", dir, file);
    SC_HANDLE s = OpenServiceA(scm, name, SERVICE_ALL_ACCESS); if (s) { DeleteService(s); CloseServiceHandle(s); }
    return CreateServiceA(scm, name, NULL, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, start, SERVICE_ERROR_NORMAL, path, NULL, NULL, NULL, NULL, NULL);
}
static DWORD state(SC_HANDLE s, DWORD *exit) { SERVICE_STATUS_PROCESS st; DWORD n; if (!QueryServiceStatusEx(s, SC_STATUS_PROCESS_INFO, (BYTE *)&st, sizeof st, &n)) return 0; if (exit) *exit = st.dwWin32ExitCode; T("driver không có pid", !st.dwProcessId); return st.dwCurrentState; }
static HANDLE dev(DWORD flags) { return CreateFileA("\\\\.\\VigilMau", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, flags, NULL); }
static void mode(const char *name, DWORD v) { char k[200]; HKEY h; snprintf(k, sizeof k, "SYSTEM\\CurrentControlSet\\Services\\%s", name); if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, k, 0, KEY_ALL_ACCESS, &h)) { RegSetValueExA(h, "Mode", 0, REG_DWORD, (BYTE *)&v, 4); RegCloseKey(h); } }
static DWORD WINAPI blocker(void *h) { DWORD v = 0, n = 0; BOOL ok = DeviceIoControl(h, M_PEND, NULL, 0, &v, 4, &n, NULL); return ok ? v : 0x80000000u | GetLastError(); }
static DWORD WINAPI hammer(void *h) { // nhiều luồng, mỗi lần một cỡ khác nhau, xen lẫn yêu cầu treo
    BYTE a[3000], b[3000]; DWORD n, wrong = 0, v; for (int i = 0; i < 300; i++) { DWORD k = (i * 37) % 3000 + 1; memset(a, i, k); if (!DeviceIoControl(h, M_XOR, a, k, b, k, &n, NULL) || n != k || b[0] != (BYTE)~i || b[k - 1] != (BYTE)~i) wrong++; if (i % 100 == 9 && (!DeviceIoControl(h, M_WORK, NULL, 0, &v, 4, &n, NULL) || v != 0x600D)) wrong++; } return wrong;
}
static BOOL get_stat(HANDLE h, Stat *q) {
    DWORD n;
    return DeviceIoControl(h, M_STAT, NULL, 0, q, sizeof *q, &n, NULL) && n == sizeof *q;
}
static BOOL wait_queue(HANDLE h, unsigned count) {
    DWORD start = GetTickCount();
    do {
        Stat q;
        if (!get_stat(h, &q)) return FALSE;
        if (q.queued == count) return TRUE;
        Sleep(1);
    } while (GetTickCount() - start < 8000);
    return FALSE;
}
static BOOL parallel_io(void) {
    enum { rounds = 128 };
    static OVERLAPPED ov[rounds][3];
    static DWORD value, result, delay, irql;
    HANDLE h = dev(FILE_FLAG_OVERLAPPED);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    HANDLE port = CreateIoCompletionPort(h, NULL, 55, 1);
    DWORD start = GetTickCount(), n;
    ULONG_PTR key;
    OVERLAPPED *who = NULL;
    int i = 0;
    if (!port) goto fail;
    for (; i < rounds; i++) {
        OVERLAPPED *a = ov[i];
        value = 55 + i;
        result = irql = 0;
        delay = 1;
        // Cùng handle, hai IRP riêng. Chỉ đánh thức sau khi driver đã nhận M_PEND.
        if (DeviceIoControl(h, M_PEND, NULL, 0, &result, 4, NULL, a) || GetLastError() != ERROR_IO_PENDING) goto fail;
        if (!DeviceIoControl(h, M_KICK, &value, 4, NULL, 0, NULL, a + 1) && GetLastError() != ERROR_IO_PENDING) goto fail;
        // DPC có thể hoàn tất sát lúc luồng gọi nhận PENDING.
        if (!DeviceIoControl(h, M_TIMER, &delay, 4, &irql, 4, NULL, a + 2) && GetLastError() != ERROR_IO_PENDING) goto fail;
        unsigned seen = 0;
        for (int j = 0; j < 3; j++) {
            DWORD elapsed = GetTickCount() - start;
            if (elapsed >= 12000 || !GetQueuedCompletionStatus(port, &n, &key, &who, 12000 - elapsed) || key != 55) goto fail;
            unsigned bit = who == a ? 1 : who == a + 1 ? 2 : who == a + 2 ? 4 : 0;
            if (!bit || (seen & bit) || n != (bit == 2 ? 0u : 4u) || who->Internal || who->InternalHigh != n) goto fail;
            seen |= bit;
        }
        if (result != value || irql != 2) goto fail;
    }
    if (GetQueuedCompletionStatus(port, &n, &key, &who, 0) || who || GetLastError() != WAIT_TIMEOUT) goto fail;
    CloseHandle(h);
    CloseHandle(port);
    return TRUE;
fail:
    printf("IOCP vòng %d, lỗi %lu, %lu ms\n", i, GetLastError(), GetTickCount() - start);
    CancelIoEx(h, NULL);
    CloseHandle(h);
    if (port) CloseHandle(port);
    return FALSE;
}
static void gone(const char *what, DWORD code, SC_HANDLE s) { // driver chết: yêu cầu báo lỗi đúng, không treo, dịch vụ về STOPPED, rồi chạy lại được
    HANDLE h = dev(0), o = dev(FILE_FLAG_OVERLAPPED), t; DWORD n, v = 0, ex = 0; OVERLAPPED ov = { .hEvent = CreateEventA(NULL, TRUE, FALSE, NULL) }; DWORD t0 = GetTickCount();
    T(what, h != INVALID_HANDLE_VALUE && o != INVALID_HANDLE_VALUE); DWORD w; T("treo sẵn", !DeviceIoControl(o, M_PEND, NULL, 0, &w, 4, NULL, &ov) && GetLastError() == ERROR_IO_PENDING); t = CreateThread(NULL, 0, blocker, h, 0, NULL);
    HANDLE k = dev(0); T("cả hai IRP đã treo", t && wait_queue(k, 2)); FAILS(what, DeviceIoControl(k, code, NULL, 0, NULL, 0, &n, NULL), ERROR_DEVICE_REMOVED);
    T("yêu cầu chồng xong với lỗi", !GetOverlappedResult(o, &ov, &n, TRUE) && GetLastError() == ERROR_DEVICE_REMOVED); T("luồng chờ được thả", WaitForSingleObject(t, 10000) == 0 && GetExitCodeThread(t, &v) && v == (0x80000000u | ERROR_DEVICE_REMOVED));
    FAILS("gọi tiếp sau khi chết", DeviceIoControl(k, M_LAST, NULL, 0, &v, 4, &n, NULL), ERROR_DEVICE_REMOVED); CloseHandle(k); CloseHandle(h); CloseHandle(o); CloseHandle(t); CloseHandle(ov.hEvent);
    FAILS("mở sau khi chết", dev(0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND); T("SCM thấy dừng", state(s, &ex) == SERVICE_STOPPED && ex == 1067); T("không chờ lâu", GetTickCount() - t0 < 20000); T("chạy lại", StartServiceA(s, 0, NULL));
}
int main(int argc, char **argv) {
    GetModuleFileNameA(NULL, dir, sizeof dir); *strrchr(dir, '\\') = 0; DWORD n, v, r[4], ex; SERVICE_STATUS st;
    if (argc > 1 && !strcmp(argv[1], "treo")) { HANDLE h = dev(0); return DeviceIoControl(h, M_PEND, NULL, 0, &v, 4, &n, NULL); }
    if (argc > 1 && !strcmp(argv[1], "con")) { HANDLE h = dev(0); return h != INVALID_HANDLE_VALUE && DeviceIoControl(h, M_LAST, NULL, 0, &v, 4, &n, NULL) ? 42 : 1; }
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS); SC_HANDLE s = make("VigilMau", "mau.sys", SERVICE_DEMAND_START); T("CreateService SERVICE_KERNEL_DRIVER", s);
    if (argc > 1) { // công tắc tắt: y như trước
        FAILS("tắt: StartService", StartServiceA(s, 0, NULL), ERROR_NOT_SUPPORTED); FAILS("tắt: mở thiết bị", dev(0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND); T("tắt: vẫn dừng", state(s, NULL) == SERVICE_STOPPED);
        DeleteService(s); CloseServiceHandle(s); printf("%d phép thử, %d sai\n", total, bad); return bad != 0;
    }
    FAILS("mở khi chưa chạy", dev(0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND);
    T("StartService", StartServiceA(s, 0, NULL)); if (state(s, NULL) != SERVICE_RUNNING) { printf("driver không chạy\n"); return 1; }
    FAILS("StartService lần hai", StartServiceA(s, 0, NULL), ERROR_SERVICE_ALREADY_RUNNING);
    HANDLE h = dev(0); T("mở thiết bị", h != INVALID_HANDLE_VALUE);
    // các kiểu truyền
    BYTE a[4096], b[4096]; for (int i = 0; i < 4096; i++) a[i] = (BYTE)(i * 7); memset(b, 0, sizeof b);
    T("BUFFERED", DeviceIoControl(h, M_XOR, a, 4096, b, 4096, &n, NULL) && n == 4096); int same = 1; for (int i = 0; i < 4096; i++) same &= b[i] == (BYTE)~a[i]; T("BUFFERED đúng nội dung", same);
    FAILS("BUFFERED ra nhỏ", DeviceIoControl(h, M_XOR, a, 64, b, 8, &n, NULL), ERROR_INSUFFICIENT_BUFFER);
    v = 0x30; T("OUT_DIRECT", DeviceIoControl(h, M_OUT, &v, 4, b, 5000 > 4096 ? 4096 : 0, &n, NULL) && n == 4096 && b[0] == 0x30 && b[100] == (BYTE)(0x30 + 100)); BYTE x[3] = { 1, 2, 3 }, y[2] = { 10, 20 }; T("IN_DIRECT", DeviceIoControl(h, M_IN, x, 3, y, 2, &n, NULL)); T("IN_DIRECT cộng cả hai vùng", DeviceIoControl(h, M_LAST, NULL, 0, &v, 4, &n, NULL) && v == 36);
    b[3] = 99; T("NEITHER", DeviceIoControl(h, M_NEITHER, x, 3, b, 8, &n, NULL) && n == 3 && b[0] == 2 && b[2] == 4 && b[3] == 99);
    FAILS("mã lạ", DeviceIoControl(h, MA(500, METHOD_BUFFERED), NULL, 0, NULL, 0, &n, NULL), ERROR_INVALID_FUNCTION); v = 0xC0000035; FAILS("NTSTATUS thành mã lỗi", DeviceIoControl(h, M_FAIL, &v, 4, NULL, 0, &n, NULL), ERROR_ALREADY_EXISTS);
    memset(b, 0, 16); FAILS("cảnh báo vẫn có dữ liệu", DeviceIoControl(h, M_WARN, NULL, 0, b, 8, &n, NULL), ERROR_MORE_DATA); T("dữ liệu cảnh báo", n == 8 && b[7] == 0x5A && !b[8]);
    FAILS("con trỏ hỏng", DeviceIoControl(h, M_XOR, (void *)0x10000, 64, b, 64, &n, NULL), ERROR_NOACCESS); T("vẫn dùng được sau con trỏ hỏng", DeviceIoControl(h, M_LAST, NULL, 0, &v, 4, &n, NULL));
    { HANDLE ro = CreateFileA("\\\\.\\VigilMau", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); FAILS("FILE_WRITE_ACCESS trong mã", DeviceIoControl(ro, M_RIGHTS, NULL, 0, NULL, 0, &n, NULL), ERROR_ACCESS_DENIED); T("có quyền ghi thì được", DeviceIoControl(h, M_RIGHTS, NULL, 0, NULL, 0, &n, NULL)); CloseHandle(ro); }
    // đọc ghi, tên phụ, từ chối, độc quyền
    T("WriteFile", WriteFile(h, "driver", 6, &n, NULL) && n == 6); memset(b, 0, 16); T("ReadFile", ReadFile(h, b, 100, &n, NULL) && n == 6 && !memcmp(b, "driver", 6));
    { OVERLAPPED at = { .Offset = 3 }; HANDLE d = CreateFileA("\\\\.\\VigilMauThang", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); T("thiết bị DO_DIRECT_IO", d != INVALID_HANDLE_VALUE); T("đọc ở vị trí", ReadFile(d, b, 100, &n, &at) && n == 3 && !memcmp(b, "ver", 3)); FAILS("độc quyền", CreateFileA("\\\\.\\VigilMauThang", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_ACCESS_DENIED); CloseHandle(d); d = CreateFileA("\\\\.\\VigilMauThang", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); T("mở lại sau khi đóng", d != INVALID_HANDLE_VALUE); CloseHandle(d); }
    { HANDLE d = CreateFileA("\\\\.\\vigilmau\\Phan\\Sau", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); WCHAR w[64] = { 0 }; T("tên phụ", DeviceIoControl(d, M_NAME, NULL, 0, w, sizeof w, &n, NULL) && !wcscmp(w, L"\\Phan\\Sau")); CloseHandle(d); FAILS("driver từ chối mở", CreateFileA("\\\\.\\VigilMau\\xx", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_ACCESS_DENIED); d = CreateFileA("\\\\?\\GLOBALROOT\\Device\\VigilMau", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); T("GLOBALROOT", d != INVALID_HANDLE_VALUE); CloseHandle(d); }
    { UNICODE_STRING u; OBJECT_ATTRIBUTES oa; IO_STATUS_BLOCK io; HANDLE d = NULL; RtlInitUnicodeString(&u, L"\\Device\\VigilMau"); InitializeObjectAttributes(&oa, &u, 0, NULL, NULL); T("NtCreateFile \\Device", !NtCreateFile(&d, GENERIC_READ | SYNCHRONIZE, &oa, &io, NULL, 0, 3, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0)); T("NtDeviceIoControlFile", !NtDeviceIoControlFile(d, NULL, NULL, NULL, &io, M_LAST, NULL, 0, &v, 4) && io.Information == 4 && v == 36); T("NtDeviceIoControlFile trả NTSTATUS của driver", (v = 0xC0000056, NtDeviceIoControlFile(d, NULL, NULL, NULL, &io, M_FAIL, &v, 4, NULL, 0) == (NTSTATUS)0xC0000056)); NtClose(d); }
    // chồng, hủy, cổng hoàn thành
    HANDLE o = dev(FILE_FLAG_OVERLAPPED); DWORD out[4] = { 0 }; OVERLAPPED ov[4]; memset(ov, 0, sizeof ov); for (int i = 0; i < 4; i++) ov[i].hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    T("chồng: treo", !DeviceIoControl(o, M_PEND, NULL, 0, &out[0], 4, NULL, &ov[0]) && GetLastError() == ERROR_IO_PENDING); FAILS("chưa xong", GetOverlappedResult(o, &ov[0], &n, FALSE), ERROR_IO_INCOMPLETE); v = 4242; T("đánh thức", DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL)); T("chồng: xong", GetOverlappedResult(o, &ov[0], &n, TRUE) && n == 4 && out[0] == 4242);
    for (int i = 0; i < 3; i++) DeviceIoControl(o, M_PEND, NULL, 0, &out[i], 4, NULL, &ov[i]);
    T("CancelIoEx một", CancelIoEx(o, &ov[1])); FAILS("bị hủy", GetOverlappedResult(o, &ov[1], &n, TRUE), ERROR_OPERATION_ABORTED); v = 7; DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL); T("thứ tự giữ nguyên", GetOverlappedResult(o, &ov[0], &n, TRUE) && out[0] == 7); T("CancelIo hết", CancelIo(o)); FAILS("bị hủy nốt", GetOverlappedResult(o, &ov[2], &n, TRUE), ERROR_OPERATION_ABORTED); FAILS("không còn gì để hủy", CancelIoEx(o, NULL), ERROR_NOT_FOUND); FAILS("không còn gì để đánh thức", DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL), ERROR_NO_MORE_ITEMS);
    { v = 60; DWORD t0 = GetTickCount(); T("hẹn giờ + DPC", DeviceIoControl(h, M_TIMER, &v, 4, &v, 4, &n, NULL) && v == 2 && GetTickCount() - t0 >= 50); T("work item", DeviceIoControl(h, M_WORK, NULL, 0, &v, 4, &n, NULL) && v == 0x600D); }
    { HANDLE p = CreateIoCompletionPort(o, NULL, 77, 1); ULONG_PTR key = 0; OVERLAPPED *who = NULL; ov[3].hEvent = NULL; out[3] = 0; DeviceIoControl(o, M_WORK, NULL, 0, &out[3], 4, NULL, &ov[3]); T("cổng hoàn thành", GetQueuedCompletionStatus(p, &n, &key, &who, 10000) && key == 77 && who == &ov[3] && n == 4 && out[3] == 0x600D); CloseHandle(p); }
    T("gọi song song trên cùng handle, mỗi IRP đúng một gói", parallel_io());
    // event của chương trình do driver bật
    { ULONG64 at; HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL), m = CreateMutexA(NULL, 0, NULL); T("đưa event", (at = (ULONG_PTR)e, DeviceIoControl(h, M_EVENT, &at, 8, NULL, 0, &n, NULL))); T("chưa bật", WaitForSingleObject(e, 0) == WAIT_TIMEOUT); T("driver bật event", DeviceIoControl(h, M_SET, NULL, 0, NULL, 0, &n, NULL) && WaitForSingleObject(e, 10000) == 0); FAILS("handle không phải event", (at = (ULONG_PTR)m, DeviceIoControl(h, M_EVENT, &at, 8, NULL, 0, &n, NULL)), ERROR_INVALID_HANDLE); CloseHandle(e); CloseHandle(m); }
    T("tự kiểm trong nhân", DeviceIoControl(h, M_SELF, NULL, 0, r, 16, &n, NULL) && n == 8 && r[0] > 50 && !r[1]); if (r[1]) printf("mau.c dòng %lu sai\n", r[1]); { FILE *f = fopen("C:\\vigil-driver-mau.txt", "rb"); char t[8] = ""; if (f) { fread(t, 1, 7, f); fclose(f); } T("tệp driver ghi", !strcmp(t, "nhan")); DeleteFileA("C:\\vigil-driver-mau.txt"); }
    { char cmd[1200]; STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; snprintf(cmd, sizeof cmd, "\"%s\\driver.exe\" con", dir); T("tiến trình thứ hai", CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)); WaitForSingleObject(pi.hProcess, 60000); GetExitCodeProcess(pi.hProcess, &v); T("dùng chung driver", v == 42); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
    { HANDLE th[4]; DWORD w = 0, t0 = GetTickCount(); for (int i = 0; i < 4; i++) th[i] = CreateThread(NULL, 0, hammer, h, 0, NULL); for (int i = 0; i < 4; i++) { WaitForSingleObject(th[i], 60000); GetExitCodeThread(th[i], &v); w += v; CloseHandle(th[i]); } T("bốn luồng dồn dập", !w); printf("1212 lời gọi: %lu ms\n", GetTickCount() - t0); }
    {
        char cmd[1200]; STARTUPINFOA si = { .cb = sizeof si }; PROCESS_INFORMATION pi;
        Stat before, q = { 0 };
        snprintf(cmd, sizeof cmd, "\"%s\\driver.exe\" treo", dir);
        BOOL started = get_stat(h, &before) && CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
        T("tạo tiến trình treo", started);
        if (started) {
            T("IRP của con đã vào hàng đợi", wait_queue(h, 1));
            T("dừng tiến trình con", TerminateProcess(pi.hProcess, 9) && WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0);
            CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
            DWORD start = GetTickCount();
            do {
                if (!get_stat(h, &q) || q.close == before.close + 1) break;
                Sleep(10);
            } while (GetTickCount() - start < 8000);
            T("chương trình bị giết: driver nhận CLEANUP và CLOSE", q.create == before.create + 1 && q.close == before.close + 1 && q.cleanup == before.cleanup + 1);
            T("hủy đúng IRP của con", !q.queued && q.cancelled == before.cancelled + 1);
            FAILS("yêu cầu của nó đã hủy", DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL), ERROR_NO_MORE_ITEMS);
        }
        T("đếm mở đóng", get_stat(h, &q) && q.create >= 7 && q.create - q.close == 2 && q.cleanup == q.close && q.cancelled == 3);
        if (bad) printf("mở %u dọn %u đóng %u hủy %u\n", q.create, q.cleanup, q.close, q.cancelled);
    }
    { LPVOID m[1024]; char nm[260]; int hit = 0; if (EnumDeviceDrivers(m, sizeof m, &n)) for (DWORD i = 0; i < n / sizeof *m; i++) if (GetDeviceDriverBaseNameA(m[i], nm, sizeof nm) && !_stricmp(nm, "mau.sys")) hit++; T("EnumDeviceDrivers thấy driver", hit == (sizeof m[0] == 8)); }
    // dừng khi còn handle: STOP_PENDING tới khi đóng hết
    DeviceIoControl(o, M_PEND, NULL, 0, &out[0], 4, NULL, &ov[0]); CloseHandle(o); T("đóng handle hủy phần treo", WaitForSingleObject(ov[0].hEvent, 10000) == 0 && (DWORD)ov[0].Internal == 0xC0000120);
    T("ControlService STOP", ControlService(s, SERVICE_CONTROL_STOP, &st)); T("còn handle: STOP_PENDING", state(s, NULL) == SERVICE_STOP_PENDING); FAILS("không mở mới được", dev(0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND); T("handle cũ vẫn dùng được", DeviceIoControl(h, M_LAST, NULL, 0, &v, 4, &n, NULL)); CloseHandle(h);
    for (int i = 0; i < 200 && state(s, &ex) != SERVICE_STOPPED; i++) Sleep(50); T("đóng xong thì dừng", state(s, &ex) == SERVICE_STOPPED && !ex); FAILS("dừng lần hai", ControlService(s, SERVICE_CONTROL_STOP, &st), ERROR_SERVICE_NOT_ACTIVE);
    // driver hỏng
    T("chạy lại", StartServiceA(s, 0, NULL)); gone("con trỏ NULL trong driver", M_CRASH, s); gone("RDMSR", M_MSR, s); gone("KeBugCheckEx", M_BSOD, s);
    { HANDLE f = dev(FILE_FLAG_OVERLAPPED); DeviceIoControl(f, M_FORGET, NULL, 0, NULL, 0, NULL, &ov[1]); DWORD t0 = GetTickCount(); CloseHandle(f); T("IRP bị bỏ quên không giữ CloseHandle mãi", GetTickCount() - t0 < 9000); }
    T("dừng", ControlService(s, SERVICE_CONTROL_STOP, &st)); for (int i = 0; i < 200 && state(s, NULL) != SERVICE_STOPPED; i++) Sleep(50); T("STOPPED ngay", state(s, NULL) == SERVICE_STOPPED);
    mode("VigilMau", 1); FAILS("DriverEntry trả lỗi", StartServiceA(s, 0, NULL), ERROR_BAD_CONFIGURATION > 0 ? RtlNtStatusToDosError((NTSTATUS)0xC0000182) : 0); mode("VigilMau", 2); FAILS("DriverEntry sập", StartServiceA(s, 0, NULL), 1067);
    mode("VigilMau", 3); T("driver không có Unload", StartServiceA(s, 0, NULL)); FAILS("không dừng được", ControlService(s, SERVICE_CONTROL_STOP, &st), ERROR_INVALID_SERVICE_CONTROL); h = dev(0); DeviceIoControl(h, M_BSOD, NULL, 0, NULL, 0, &n, NULL); CloseHandle(h); mode("VigilMau", 0);
    { SC_HANDLE t = make("VigilThieu", "thieu.sys", SERVICE_DEMAND_START); FAILS("thiếu hàm nhân", StartServiceA(t, 0, NULL), ERROR_PROC_NOT_FOUND); DeleteService(t); CloseServiceHandle(t); t = make("VigilMat", "khong-co.sys", SERVICE_DEMAND_START); FAILS("không có tệp", StartServiceA(t, 0, NULL), ERROR_FILE_NOT_FOUND); DeleteService(t); CloseServiceHandle(t); t = make("VigilTat", "mau.sys", SERVICE_DISABLED); FAILS("dịch vụ bị tắt", StartServiceA(t, 0, NULL), ERROR_SERVICE_DISABLED); DeleteService(t); CloseServiceHandle(t); }
    { NTSTATUS (NTAPI *load)(UNICODE_STRING *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtLoadDriver"), (NTAPI *drop)(UNICODE_STRING *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtUnloadDriver"); UNICODE_STRING u; RtlInitUnicodeString(&u, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\VigilMau"); T("NtLoadDriver", load(&u) == 0); T("NtLoadDriver lần hai", load(&u) == (NTSTATUS)0xC000010E); h = dev(0); T("mở sau NtLoadDriver", h != INVALID_HANDLE_VALUE); CloseHandle(h); T("NtUnloadDriver", drop(&u) == 0); T("đã dừng", state(s, NULL) == SERVICE_STOPPED); RtlInitUnicodeString(&u, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\KhongCo"); T("NtLoadDriver khóa lạ", load(&u) == (NTSTATUS)0xC0000034); }
    T("xóa dịch vụ", DeleteService(s)); printf("%d phép thử, %d sai\n", total, bad); return bad != 0;
}
