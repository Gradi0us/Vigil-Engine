// Thử driver KMDF mẫu (guest/driver/kmdf.c), dựng theo hai đời nối bảng hàm: kmdf.sys (1.33) và kmdf9.sys (1.9)
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <string.h>
#include "driver/mau.h"
static int total, bad;
static void check(int ok, const char *name, int line) { DWORD e = GetLastError(); total++; if (!ok) { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); } }
#define T(name, cond) check(!!(cond), name, __LINE__)
#define FAILS(name, call, e) do { SetLastError(0); int r = !!(call); T(name, !r && GetLastError() == (e)); } while (0)
static HANDLE dev(const char *tail, DWORD flags) { char n[80]; snprintf(n, sizeof n, "\\\\.\\VigilKmdf%s", tail); return CreateFileA(n, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, flags, NULL); }
static DWORD WINAPI hammer(void *h) { BYTE a[2000], b[2000]; DWORD n, w = 0; for (int i = 0; i < 200; i++) { DWORD k = i * 37 % 2000 + 1; memset(a, i, k); if (!DeviceIoControl(h, M_XOR, a, k, b, k, &n, NULL) || n != k || b[k - 1] != (BYTE)~i) w++; } return w; }
static void run(SC_HANDLE scm, const char *dir, const char *file, DWORD minor) {
    char path[1200]; snprintf(path, sizeof path, "%s\\%s", dir, file); SC_HANDLE s = OpenServiceA(scm, "VigilKmdf", SERVICE_ALL_ACCESS); if (s) { DeleteService(s); CloseServiceHandle(s); }
    s = CreateServiceA(scm, "VigilKmdf", NULL, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, path, NULL, NULL, NULL, NULL, NULL); T("StartService", StartServiceA(s, 0, NULL)); SERVICE_STATUS st; DWORD n, v, r[2] = { 0 };
    HANDLE h = dev("", 0), o = dev("", FILE_FLAG_OVERLAPPED); T("mở", h != INVALID_HANDLE_VALUE && o != INVALID_HANDLE_VALUE); if (h == INVALID_HANDLE_VALUE) return;
    BYTE a[300], b[300]; for (int i = 0; i < 300; i++) a[i] = (BYTE)i; T("BUFFERED", DeviceIoControl(h, M_XOR, a, 300, b, 300, &n, NULL) && n == 300 && b[7] == (BYTE)~7); FAILS("ra nhỏ", DeviceIoControl(h, M_XOR, a, 300, b, 10, &n, NULL), ERROR_INSUFFICIENT_BUFFER); FAILS("vào rỗng", DeviceIoControl(h, M_XOR, NULL, 0, b, 10, &n, NULL), ERROR_INSUFFICIENT_BUFFER);
    v = 9; T("OUT_DIRECT", DeviceIoControl(h, M_OUT, &v, 4, b, 300, &n, NULL) && n == 300 && b[20] == 29); FAILS("NEITHER", DeviceIoControl(h, M_NEITHER, a, 4, b, 4, &n, NULL), ERROR_INVALID_FUNCTION); FAILS("mã lạ", DeviceIoControl(h, MA(500, 0), NULL, 0, NULL, 0, &n, NULL), ERROR_INVALID_FUNCTION);
    T("ghi", WriteFile(h, "kmdf", 4, &n, NULL) && n == 4); T("đọc", ReadFile(h, b, 100, &n, NULL) && n == 4 && !memcmp(b, "kmdf", 4)); T("đọc 0 byte xong ngay", ReadFile(h, b, 0, &n, NULL) && !n);
    { HANDLE d = dev("\\Tep", 0); WCHAR w[32] = { 0 }; T("tên tệp, ngữ cảnh tệp", DeviceIoControl(d, M_NAME, NULL, 0, w, sizeof w, &n, NULL) && !wcscmp(w, L"\\Tep")); CloseHandle(d); FAILS("EvtDeviceFileCreate từ chối", dev("\\xx", 0) != INVALID_HANDLE_VALUE, ERROR_ACCESS_DENIED); }
    OVERLAPPED ov[4]; DWORD out[4]; memset(ov, 0, sizeof ov); for (int i = 0; i < 4; i++) ov[i].hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (int i = 0; i < 3; i++) T("treo trong hàng thủ công", !DeviceIoControl(o, M_PEND, NULL, 0, &out[i], 4, NULL, &ov[i]) && GetLastError() == ERROR_IO_PENDING);
    T("FindRequest giữ tham chiếu cái giữa", DeviceIoControl(h, MA(20, METHOD_BUFFERED), NULL, 0, NULL, 0, &n, NULL));
    T("hủy cái giữa", CancelIoEx(o, &ov[1])); FAILS("đã hủy", GetOverlappedResult(o, &ov[1], &n, TRUE), ERROR_OPERATION_ABORTED);
    T("RetrieveFoundRequest sau hủy trả NOT_FOUND", DeviceIoControl(h, MA(21, METHOD_BUFFERED), NULL, 0, NULL, 0, &n, NULL));
    v = 81; T("lấy cái đầu", DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL) && GetOverlappedResult(o, &ov[0], &n, TRUE) && out[0] == 81); v = 82; T("lấy cái sau", DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL) && GetOverlappedResult(o, &ov[2], &n, TRUE) && out[2] == 82); FAILS("hàng rỗng", DeviceIoControl(h, M_KICK, &v, 4, NULL, 0, &n, NULL), ERROR_NO_MORE_ITEMS);
    for (int i = 0; i < 4; i++) { out[i] = i + 1; DeviceIoControl(o, M_LAST, &out[i], 4, &out[i], 4, NULL, &ov[i]); } { int ok = 1; for (int i = 0; i < 4; i++) ok &= GetOverlappedResult(o, &ov[i], &n, TRUE) && n == 4 && out[i] == 0; T("hàng tuần tự: lần lượt từng cái", ok); }
    DeviceIoControl(o, M_FORGET, NULL, 0, NULL, 0, NULL, &ov[0]); Sleep(50); T("MarkCancelable rồi hủy", CancelIoEx(o, &ov[0])); FAILS("EvtRequestCancel", GetOverlappedResult(o, &ov[0], &n, TRUE), ERROR_OPERATION_ABORTED);
    v = 40; DWORD t0 = GetTickCount(); T("WDFTIMER", DeviceIoControl(h, M_TIMER, &v, 4, &v, 4, &n, NULL) && v == 2 && GetTickCount() - t0 >= 30); T("WDFWORKITEM", DeviceIoControl(h, M_WORK, NULL, 0, &v, 4, &n, NULL) && v == 0x600D);
    { HANDLE t[4]; DWORD w = 0; for (int i = 0; i < 4; i++) t[i] = CreateThread(NULL, 0, hammer, h, 0, NULL); for (int i = 0; i < 4; i++) { WaitForSingleObject(t[i], 60000); GetExitCodeThread(t[i], &v); w += v; CloseHandle(t[i]); } T("bốn luồng dồn dập", !w); }
    T("tự kiểm", DeviceIoControl(h, M_SELF, NULL, 0, r, 8, &n, NULL) && r[0] > 35 && !r[1]); if (r[1]) printf("kmdf.c dòng %lu sai\n", r[1]);
    DeviceIoControl(o, M_PEND, NULL, 0, &out[0], 4, NULL, &ov[0]); CloseHandle(o); T("đóng handle hủy phần treo", WaitForSingleObject(ov[0].hEvent, 10000) == 0 && (DWORD)ov[0].Internal == 0xC0000120);
    { Stat q; T("đếm", DeviceIoControl(h, M_STAT, NULL, 0, &q, sizeof q, &n, NULL) && q.create == 4 && q.close == 2 && q.cleanup == 2 && q.cancelled == 3 && q.unused[0] > 800 && q.unused[1] == minor); if (bad) printf("mở %u dọn %u đóng %u hủy %u xong %u bản %u\n", q.create, q.cleanup, q.close, q.cancelled, q.unused[0], q.unused[1]); }
    FAILS("hoàn thành hai lần: driver dừng", DeviceIoControl(h, M_CRASH, NULL, 0, NULL, 0, &n, NULL) && DeviceIoControl(h, M_WORK, NULL, 0, &v, 4, &n, NULL), ERROR_DEVICE_REMOVED); CloseHandle(h); for (int i = 0; i < 100 && QueryServiceStatus(s, &st) && st.dwCurrentState != SERVICE_STOPPED; i++) Sleep(20);
    T("chạy lại", StartServiceA(s, 0, NULL)); T("dừng", ControlService(s, SERVICE_CONTROL_STOP, &st)); for (int i = 0; i < 200 && QueryServiceStatus(s, &st) && st.dwCurrentState != SERVICE_STOPPED; i++) Sleep(20); T("STOPPED, không lỗi", st.dwCurrentState == SERVICE_STOPPED && !st.dwWin32ExitCode);
    for (int i = 0; i < 4; i++) CloseHandle(ov[i].hEvent);
    T("xóa", DeleteService(s)); CloseServiceHandle(s);
}
int main(void) {
    char dir[1024]; GetModuleFileNameA(NULL, dir, sizeof dir); *strrchr(dir, '\\') = 0; SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    run(scm, dir, "kmdf.sys", 33); run(scm, dir, "kmdf9.sys", 9); printf("%d phép thử, %d sai\n", total, bad); return bad != 0;
}
