// Thiết bị phía chương trình: DeviceIoControl với OVERLAPPED, event, cổng hoàn thành; đĩa, ổ, MountPointManager; liệt kê thiết bị và driver.
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#define INITGUID
#include <winsock2.h>
#include <windows.h>
#include <winternl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <psapi.h>
#include <initguid.h>
#include <wbemcli.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int total, bad;
static void check(int ok, const char *name, int line) { DWORD e = GetLastError(); total++; if (!ok) { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); } }
#define T(name, cond) check(!!(cond), name, __LINE__)
#define FAILS(name, call, e) do { SetLastError(0); int r_ = !!(call); T(name, !r_ && GetLastError() == (e)); } while (0)
typedef unsigned char u8;
typedef unsigned u32;
#define NT(n) ((void *)GetProcAddress(GetModuleHandleA("ntdll"), n))
typedef LONG (NTAPI *IoctlFn)(HANDLE, HANDLE, void *, void *, IO_STATUS_BLOCK *, ULONG, void *, ULONG, void *, ULONG);

static HANDLE dev(const char *n, DWORD flags) { return CreateFileA(n, 0, 3, NULL, OPEN_EXISTING, flags, NULL); }
static int apc_n; static void NTAPI apc(void *ctx, IO_STATUS_BLOCK *io, ULONG r) { (void)r; if (ctx == (void *)77 && io->Information == 12) apc_n++; }

static void overlapped(void) {
    u8 b[64]; DWORD n = 99; ULONG_PTR key; OVERLAPPED *got, ov = { 0 };
    HANDLE h = dev("\\\\.\\C:", FILE_FLAG_OVERLAPPED), ev = CreateEventA(NULL, TRUE, TRUE, NULL), port = CreateIoCompletionPort(h, NULL, 42, 0);
    T("mở ổ kiểu OVERLAPPED", h != INVALID_HANDLE_VALUE); T("gắn thiết bị vào cổng", port);
    ov.hEvent = ev;
    T("gọi có OVERLAPPED", DeviceIoControl(h, 0x2D1080, NULL, 0, b, 64, NULL, &ov)); T("event được bật", !WaitForSingleObject(ev, 1000));
    T("GetOverlappedResult", GetOverlappedResult(h, &ov, &n, FALSE) && n == 12 && !ov.Internal && ov.InternalHigh == 12);
    T("gói trong cổng", GetQueuedCompletionStatus(port, &n, &key, &got, 1000) && n == 12 && key == 42 && got == &ov);
    // hEvent có bit thấp: không gửi gói
    ov.hEvent = (HANDLE)((ULONG_PTR)ev | 1); T("bit thấp của hEvent", DeviceIoControl(h, 0x2D1080, NULL, 0, b, 64, &n, &ov)); FAILS("không có gói", GetQueuedCompletionStatus(port, &n, &key, &got, 0), WAIT_TIMEOUT); T("OVERLAPPED ra NULL", !got);
    // hỏng: event bị tắt lúc bắt đầu, không gói nào
    ov.hEvent = ev; SetEvent(ev); FAILS("mã lạ", DeviceIoControl(h, 0x2DFFF0, NULL, 0, b, 64, &n, &ov), ERROR_INVALID_FUNCTION); T("event đã tắt", WaitForSingleObject(ev, 0) == WAIT_TIMEOUT); FAILS("hỏng thì không có gói", GetQueuedCompletionStatus(port, &n, &key, &got, 0), WAIT_TIMEOUT);
    // GET_DEVICE_NUMBER thiếu bộ đệm là lỗi tức thời, không chuyển một phần.
    SetEvent(ev); n = 0; ov.InternalHigh = 91; memset(b, 0xaa, sizeof b);
    FAILS("số thiết bị thiếu chỗ", DeviceIoControl(h, 0x2D1080, NULL, 0, b, 8, &n, &ov), ERROR_INSUFFICIENT_BUFFER);
    T("không ghi một phần", n == 0 && b[0] == 0xaa && ov.Internal == 0x103 && ov.InternalHigh == 91);
    T("thiếu chỗ tắt event", WaitForSingleObject(ev, 0) == WAIT_TIMEOUT);
    FAILS("thiếu chỗ không có gói", GetQueuedCompletionStatus(port, &n, &key, &got, 0), WAIT_TIMEOUT);
    // MOUNTDEV_QUERY_DEVICE_NAME trả một phần: chỉ NameLength, vẫn có gói báo lỗi.
    BOOL success = DeviceIoControl(h, 0x4D0008, NULL, 0, b, 8, &n, &ov); DWORD err = GetLastError();
    T("trả một phần", !success && (err == ERROR_MORE_DATA || err == ERROR_IO_PENDING));
    FAILS("gói báo một phần", GetQueuedCompletionStatus(port, &n, &key, &got, 1000), ERROR_MORE_DATA); T("gói có OVERLAPPED", got == &ov && n == 2);
    FAILS("GetOverlappedResult một phần", GetOverlappedResult(h, &ov, &n, FALSE), ERROR_MORE_DATA);
    T("số byte một phần", n == 2 && *(USHORT *)b > 8 && b[2] == 0xaa);
    T("bỏ gói khi xong ngay", SetFileCompletionNotificationModes(h, 1) && DeviceIoControl(h, 0x2D1080, NULL, 0, b, 64, &n, &ov) && n == 12 && !WaitForSingleObject(ev, 0)); FAILS("không gói", GetQueuedCompletionStatus(port, &n, &key, &got, 0), WAIT_TIMEOUT);
    CloseHandle(h);
    // ntdll: ngữ cảnh APC là khoá của gói; APC chạy khi chờ kiểu báo được
    IoctlFn ioctl = NT("NtDeviceIoControlFile"); IO_STATUS_BLOCK io = { 0 }; h = dev("\\\\.\\C:", FILE_FLAG_OVERLAPPED);
    T("Nt: xong ngay", ioctl && !ioctl(h, ev, NULL, NULL, &io, 0x2D1080, NULL, 0, b, 64) && io.Information == 12 && !io.Status);
    io.Status = 0x12345678; io.Information = 1234; SetEvent(ev);
    T("Nt: thiếu chỗ giữ IOSB", (u32)ioctl(h, ev, NULL, NULL, &io, 0x2D1080, NULL, 0, b, 8) == 0xC0000023u && io.Status == 0x12345678 && io.Information == 1234 && WaitForSingleObject(ev, 0) == WAIT_TIMEOUT);
    T("Nt: APC", !ioctl(h, NULL, apc, (void *)77, &io, 0x2D1080, NULL, 0, b, 64) && SleepEx(100, TRUE) == WAIT_IO_COMPLETION && apc_n == 1);
    port = CreateIoCompletionPort(h, NULL, 7, 0); T("Nt: gói theo ngữ cảnh", !ioctl(h, NULL, NULL, (void *)0x1230, &io, 0x2D1080, NULL, 0, b, 64) && GetQueuedCompletionStatus(port, &n, &key, &got, 1000) && key == 7 && got == (void *)0x1230 && n == 12);
    T("Nt: không ngữ cảnh thì không gói", !ioctl(h, NULL, NULL, NULL, &io, 0x2D1080, NULL, 0, b, 64) && !GetQueuedCompletionStatus(port, &n, &key, &got, 0));
    T("Nt: mã lạ", (u32)ioctl(h, NULL, NULL, NULL, &io, 0x2DFFF0, NULL, 0, b, 64) == 0xC0000010u); T("Nt: handle sai", (u32)ioctl((HANDLE)0x7ffc, NULL, NULL, NULL, &io, 0x2D1080, NULL, 0, b, 64) == 0xC0000008u);
    CloseHandle(h); CloseHandle(port);
    // tệp thường: FSCTL cũng qua cổng
    char p[MAX_PATH]; GetTempPathA(MAX_PATH, p); strcat(p, "tb.bin"); h = CreateFileA(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL); port = CreateIoCompletionPort(h, NULL, 5, 0);
    ov.hEvent = NULL; T("FSCTL trên tệp qua cổng", DeviceIoControl(h, FSCTL_GET_COMPRESSION, NULL, 0, b, 2, NULL, &ov) && GetQueuedCompletionStatus(port, &n, &key, &got, 1000) && key == 5 && n == 2 && got == &ov);
    CloseHandle(h); CloseHandle(port); CloseHandle(ev);
}

static void disks(void) {
    for (int i = 0; i < 2; i++) {
        HANDLE d = dev(i ? "\\\\.\\PhysicalDrive0" : "\\\\.\\C:", 0);
        for (DWORD size = 0; size <= 13; size++) {
            u8 data[16], sentinel[16]; memset(data, 0xaa, sizeof data); memcpy(sentinel, data, sizeof data);
            DWORD bytes = 0;
            BOOL ok = DeviceIoControl(d, 0x2D1080, NULL, 0, data, size, &bytes, NULL);
            if (size < 12) T("số thiết bị: thiếu chỗ", !ok && GetLastError() == ERROR_INSUFFICIENT_BUFFER && !bytes && !memcmp(data, sentinel, sizeof data));
            else T("số thiết bị: đủ chỗ", ok && bytes == 12 && data[12] == 0xaa);
        }
        CloseHandle(d);
    }
    u8 b[1024]; DWORD n; HANDLE h = dev("\\\\.\\PhysicalDrive0", 0); u32 q[3] = { 0 };
    T("kiểu tệp", GetFileType(h) == FILE_TYPE_DISK); FAILS("đọc thẳng", ReadFile(h, b, 512, &n, NULL), ERROR_ACCESS_DENIED);
    q[0] = 7; T("không trễ dời đầu đọc", DeviceIoControl(h, 0x2D1400, q, 12, b, 64, &n, NULL) && n == 12 && !b[8]); q[0] = 8; T("có TRIM", DeviceIoControl(h, 0x2D1400, q, 12, b, 64, &n, NULL) && b[8]); q[0] = 6; T("ô 512/4096", DeviceIoControl(h, 0x2D1400, q, 12, b, 64, &n, NULL) && *(u32 *)(b + 16) == 512 && *(u32 *)(b + 20) == 4096);
    LONGLONG len; T("cỡ đĩa", DeviceIoControl(h, 0x7405C, NULL, 0, &len, 8, &n, NULL) && len > 1 << 20); T("sức chứa khớp", DeviceIoControl(h, 0x2D5140, NULL, 0, b, 64, &n, NULL) && *(LONGLONG *)(b + 24) == len && *(LONGLONG *)(b + 16) == len / 512);
    T("hình học khớp", DeviceIoControl(h, 0x700A0, NULL, 0, b, 1024, &n, NULL) && *(LONGLONG *)(b + 24) == len); T("tháo nóng", DeviceIoControl(h, 0x2D0C14, NULL, 0, b, 64, &n, NULL) && n == 8 && !b[4] && !b[6]); T("tên thiết bị", DeviceIoControl(h, 0x4D0008, NULL, 0, b, 64, &n, NULL) && !wcsncmp((WCHAR *)(b + 2), L"\\Device\\Harddisk0\\DR0", *(USHORT *)b / 2));
    FAILS("không biết mã này", DeviceIoControl(h, 0x74080, NULL, 0, b, 64, &n, NULL), ERROR_ACCESS_DENIED); CloseHandle(h);
    h = dev("\\\\.\\c:", 0); T("ổ C: chỉ là phần của đĩa", DeviceIoControl(h, 0x7405C, NULL, 0, b, 64, &n, NULL) && *(LONGLONG *)b < len); CloseHandle(h);
    h = dev("\\\\?\\Volume{56474c00-0000-0000-0000-000000000043}", 0); T("mở theo tên Volume{}", h != INVALID_HANDLE_VALUE); CloseHandle(h);
    FAILS("đĩa 7 không có", dev("\\\\.\\PhysicalDrive7", 0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND); FAILS("thiết bị lạ", dev("\\\\.\\KhongCoThietBiNay", 0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND);
    FAILS("tạo thiết bị lạ", CreateFileA("\\\\.\\KhongCo2", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND); FAILS("cổng COM", dev("\\\\.\\COM1", 0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND);
    h = CreateFileA("\\\\.\\NUL", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); T("NUL", h != INVALID_HANDLE_VALUE && WriteFile(h, "a", 1, &n, NULL)); CloseHandle(h);
    h = CreateFileA("\\\\.\\MountPointManager", 0, 3, NULL, OPEN_EXISTING, 0, NULL); struct { USHORT len; WCHAR s[40]; } in = { 46, L"\\Device\\HarddiskVolume1" }; T("MountPointManager", h != INVALID_HANDLE_VALUE && DeviceIoControl(h, 0x6D0030, &in, sizeof in, b, 64, &n, NULL) && !wcscmp((WCHAR *)(b + 4), L"C:")); CloseHandle(h);
    // qua ntdll, tên kiểu NT
    LONG (NTAPI *open)(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, ULONG, ULONG) = NT("NtOpenFile"); static const WCHAR *const names[] = { L"\\??\\PhysicalDrive0", L"\\Device\\Harddisk0\\DR0", L"\\??\\C:", L"\\DosDevices\\C:", L"\\Device\\HarddiskVolume1" };
    for (int i = 0; i < 5; i++) { UNICODE_STRING s; RtlInitUnicodeString(&s, names[i]); OBJECT_ATTRIBUTES oa; InitializeObjectAttributes(&oa, &s, 0x40, NULL, NULL); IO_STATUS_BLOCK io; h = NULL; LONG r = open(&h, SYNCHRONIZE, &oa, &io, 7, 0x20); if (r || !DeviceIoControl(h, 0x7405C, NULL, 0, b, 64, &n, NULL)) { printf("SAI mở kiểu NT %ls %lx\n", names[i], r); bad++; } total++; if (h) CloseHandle(h); }
}

// \\Device\\Afd: cách mio (Rust), wepoll và libuv chờ nhiều socket
typedef struct { LARGE_INTEGER timeout; ULONG n, exclusive; struct { HANDLE h; ULONG events; LONG status; } e[2]; } Poll;
static HANDLE afd, afd_port; static IoctlFn afd_ioctl;
static LONG ask(SOCKET s, ULONG ev, Poll *p, IO_STATUS_BLOCK *io, LONGLONG t) { memset(p, 0, sizeof *p); p->timeout.QuadPart = t; p->n = 1; p->e[0].h = (HANDLE)s; p->e[0].events = ev; io->Status = 0x103; return afd_ioctl(afd, NULL, NULL, io, io, 0x12024, p, sizeof *p, p, sizeof *p); }
static ULONG reply(IO_STATUS_BLOCK *io, Poll *p, DWORD ms) { OVERLAPPED_ENTRY e[4]; ULONG n = 0; if (!GetQueuedCompletionStatusEx(afd_port, e, 4, &n, ms, FALSE) || n != 1 || (void *)e[0].lpOverlapped != io || e[0].lpCompletionKey != 9) return 0; return io->Status ? (ULONG)io->Status : p->n == 1 ? p->e[0].events : 0; }
static DWORD WINAPI late_send(void *s) { Sleep(100); send((SOCKET)s, "xin", 3, 0); return 0; }
static void afd_poll(void) {
    enum { REV = 1, SND = 4, DIS = 8, ABT = 0x10, LCL = 0x20, ACC = 0x80, CFAIL = 0x100, ALL = 0x1ff }; WSADATA w; WSAStartup(0x202, &w); afd_ioctl = NT("NtDeviceIoControlFile"); Poll p, p2; IO_STATUS_BLOCK io = { 0 }, io2 = { 0 }, x;
    LONG (NTAPI *create)(HANDLE *, ULONG, OBJECT_ATTRIBUTES *, IO_STATUS_BLOCK *, LARGE_INTEGER *, ULONG, ULONG, ULONG, ULONG, void *, ULONG) = NT("NtCreateFile"); LONG (NTAPI *cancel)(HANDLE, IO_STATUS_BLOCK *, IO_STATUS_BLOCK *) = NT("NtCancelIoFileEx");
    UNICODE_STRING nm; RtlInitUnicodeString(&nm, L"\\Device\\Afd\\Mio"); OBJECT_ATTRIBUTES oa; InitializeObjectAttributes(&oa, &nm, 0, NULL, NULL);
    T("mở \\Device\\Afd", !create(&afd, SYNCHRONIZE, &oa, &x, NULL, 0, 3, 1, 0, NULL, 0)); afd_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0); T("gắn Afd vào cổng", CreateIoCompletionPort(afd, afd_port, 9, 0) && SetFileCompletionNotificationModes(afd, 2));
    SOCKET l = socket(AF_INET, SOCK_STREAM, 0), a = socket(AF_INET, SOCK_STREAM, 0), b; struct sockaddr_in at = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) }; int k = sizeof at; bind(l, (void *)&at, k); listen(l, 5); getsockname(l, (void *)&at, &k);
    T("chờ khách: treo", (ULONG)ask(l, ACC, &p, &io, INT64_MAX) == 0x103); T("chưa có khách", !reply(&io, &p, 30));
    connect(a, (void *)&at, k); T("có khách", reply(&io, &p, 3000) == ACC && p.e[0].h == (HANDLE)l); b = accept(l, NULL, NULL);
    T("ghi được ngay", !ask(b, SND | REV, &p, &io, INT64_MAX) && reply(&io, &p, 1000) == SND);
#ifdef VIGIL_AFD_STRESS
#ifndef VIGIL_AFD_COUNT
#define VIGIL_AFD_COUNT 64
#endif
    puts("QA648 before");
    Sleep(1200);
    for (int i = 0; i < VIGIL_AFD_COUNT; ++i) {
        T("timed poll", (ULONG)ask(b, REV, &p, &io, -300000000LL) == 0x103);
        T("timed cancel", !cancel(afd, &io, &x) && reply(&io, &p, 1000) == 0xC0000120u);
    }
    Sleep(300);
    puts("QA648 after");
    Sleep(1200);
#endif
    HANDLE t = NULL; T("đọc: treo", (ULONG)ask(b, REV | DIS | ABT, &p, &io, INT64_MAX) == 0x103); t = CreateThread(NULL, 0, late_send, (void *)a, 0, NULL); T("dữ liệu tới", reply(&io, &p, 3000) == REV); WaitForSingleObject(t, 5000); CloseHandle(t);
    char buf[8]; T("đọc ra", recv(b, buf, 8, 0) == 3); T("treo lần hai", (ULONG)ask(b, REV | DIS, &p, &io, INT64_MAX) == 0x103 && (ULONG)ask(b, REV, &p2, &io2, INT64_MAX) == 0x103);
    T("hủy", !cancel(afd, &io2, &x) && reply(&io2, &p2, 1000) == 0xC0000120u); T("hủy lần nữa: không còn", (ULONG)cancel(afd, &io2, &x) == 0xC0000225u);
    shutdown(a, SD_SEND); T("bên kia đóng chiều gửi", reply(&io, &p, 3000) == DIS);
    T("hết hạn", (ULONG)ask(b, REV, &p, &io, -500000) == 0x103 && reply(&io, &p, 3000) == 0x102);
    T("tự đóng", (ULONG)ask(l, ACC, &p, &io, INT64_MAX) == 0x103 && !closesocket(l) && reply(&io, &p, 1000) == LCL);
    SOCKET d = socket(AF_INET, SOCK_STREAM, 0); u_long one = 1; ioctlsocket(d, FIONBIO, &one); connect(d, (void *)&at, k); T("nối hỏng", ask(d, SND | CFAIL, &p, &io, INT64_MAX) != 0xC0000010 && reply(&io, &p, 5000) == CFAIL); int e = 0; k = 4; getsockopt(d, SOL_SOCKET, SO_ERROR, (char *)&e, &k); T("lý do nối hỏng", e == WSAECONNREFUSED);
    T("handle không phải socket", (ULONG)ask((SOCKET)afd, REV, &p, &io, INT64_MAX) == 0xC0000008u); closesocket(a); closesocket(b); closesocket(d); CloseHandle(afd); CloseHandle(afd_port);
}

static int count_class(const char *name, char *first_id, char *version) { // số thiết bị của một lớp
    GUID g[4]; DWORD n = 0; if (!SetupDiClassGuidsFromNameA(name, g, 4, &n) || !n) return -1; HDEVINFO s = SetupDiGetClassDevsA(g, NULL, NULL, DIGCF_PRESENT); SP_DEVINFO_DATA d = { sizeof d }; int k = 0;
    for (; SetupDiEnumDeviceInfo(s, (DWORD)k, &d); k++) if (!k) {
        if (first_id) SetupDiGetDeviceInstanceIdA(s, &d, first_id, 300, NULL);
        SP_DRVINFO_DATA_A v = { sizeof v }; if (version && SetupDiBuildDriverInfoList(s, &d, SPDIT_COMPATDRIVER) && SetupDiEnumDriverInfoA(s, &d, SPDIT_COMPATDRIVER, 0, &v)) sprintf(version, "%u.%u.%u.%u", (unsigned)(v.DriverVersion >> 48), (unsigned)(v.DriverVersion >> 32 & 0xffff), (unsigned)(v.DriverVersion >> 16 & 0xffff), (unsigned)(v.DriverVersion & 0xffff));
    }
    SetupDiDestroyDeviceInfoList(s); return k;
}
static void devices(void) {
    char id[300] = "", ver[64] = "", b[600]; DWORD n; T("một ổ đĩa", count_class("DiskDrive", NULL, ver) == 1 && !strncmp(ver, "10.", 3)); T("một phân vùng", count_class("Volume", NULL, NULL) == 1); T("hai đầu tiếng", count_class("AudioEndpoint", id, NULL) == 2 && !strncmp(id, "SWD\\MMDEVAPI\\", 13)); T("bàn phím", count_class("Keyboard", NULL, NULL) == 1); T("chuột", count_class("Mouse", NULL, NULL) == 1); T("lớp USB có mặt", count_class("USB", NULL, NULL) >= 0); T("lớp SoftwareDevice có mặt", count_class("SoftwareDevice", NULL, NULL) == 0);
    // tên của Raw Input là một giao diện thật trong setupapi, và mở nó thì bị từ chối như Windows
    RAWINPUTDEVICELIST l[8]; UINT rn = 8, k = GetRawInputDeviceList(l, &rn, sizeof *l), seen = 0; for (UINT i = 0; i < k; i++) { UINT z = 0; T("cỡ tên", !GetRawInputDeviceInfoA(l[i].hDevice, RIDI_DEVICENAME, NULL, &z) && z > 10); z = sizeof b; if ((int)GetRawInputDeviceInfoA(l[i].hDevice, RIDI_DEVICENAME, b, &z) > 0) { HDEVINFO s = SetupDiCreateDeviceInfoList(NULL, NULL); SP_DEVICE_INTERFACE_DATA f = { sizeof f }; seen += SetupDiOpenDeviceInterfaceA(s, b, 0, &f); SetupDiDestroyDeviceInfoList(s); FAILS("mở thẳng bàn phím, chuột", CreateFileA(b, GENERIC_READ | GENERIC_WRITE, 3, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_ACCESS_DENIED); } }
    T("Raw Input khớp setupapi", k == 2 && seen == 2); UINT z = 8; T("tên quá chỗ", GetRawInputDeviceInfoA(l[0].hDevice, RIDI_DEVICENAME, b, &z) == ~0u && GetLastError() == ERROR_INSUFFICIENT_BUFFER); FAILS("thiết bị thô lạ", GetRawInputDeviceInfoA((HANDLE)0x99, RIDI_DEVICENAME, NULL, &z) != ~0u, ERROR_INVALID_HANDLE); FAILS("giao diện lạ", dev("\\\\?\\hid#vid_dead&pid_beef#1#{4d1e55b2-f16f-11cf-88cb-001111000030}", 0) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND);
    // driver của nhân
    LPVOID base[64]; T("EnumDeviceDrivers", EnumDeviceDrivers(base, sizeof base, &n) && n >= 16); T("tên nhân", GetDeviceDriverBaseNameA(base[0], b, 300) == 12 && !strcmp(b, "ntoskrnl.exe")); FAILS("driver lạ", GetDeviceDriverBaseNameA((void *)0x1000, b, 300), ERROR_INVALID_HANDLE);
    LONG (NTAPI *qsi)(ULONG, void *, ULONG, ULONG *) = NT("NtQuerySystemInformation"); ULONG need = 0; T("lớp 11: hỏi cỡ", (u32)qsi(11, NULL, 0, &need) == 0xC0000004u && need > 8); u8 *m = calloc(1, need); T("lớp 11", !qsi(11, m, need, &need) && *(u32 *)m == n / 8 && *(void **)(m + 24) == base[0] && !strcmp((char *)m + 48 + *(USHORT *)(m + 46), "ntoskrnl.exe")); free(m);
    T("lớp 77", (u32)qsi(77, NULL, 0, &need) == 0xC0000004u && need == n / 8 * 320 + 2); need = 0; qsi(5, NULL, 0, &need); m = calloc(1, need += 4096); T("lớp 5", need > 4096 && !qsi(5, m, need, &need)); int me = 0; for (u8 *p = m;; p += *(u32 *)p) { UNICODE_STRING *u = (void *)(p + 56); if (*(ULONG_PTR *)(p + 80) == GetCurrentProcessId()) me = !_wcsicmp(u->Buffer, L"thietbi.exe") && *(u32 *)(p + 4) >= 1 && *(ULONG_PTR *)(p + 256 + 40) == GetCurrentProcessId(); if (!*(u32 *)p) break; } T("tìm thấy mình trong lớp 5", me); free(m);
    struct { ULONG len, opt; } ci = { 8, 77 }; T("không có kiểm chữ ký nhân", !qsi(103, &ci, 8, &need) && !ci.opt); T("lớp lạ", (u32)qsi(0x7fff, b, 8, &need) == 0xC0000003u);
    // winusb.dll nạp được, hỏng đúng cách
    HMODULE wu = LoadLibraryA("winusb.dll"); BOOL (WINAPI *init)(HANDLE, void **) = (void *)GetProcAddress(wu, "WinUsb_Initialize"); BOOL (WINAPI *rd)(void *, UCHAR, void *, ULONG, ULONG *, void *) = (void *)GetProcAddress(wu, "WinUsb_ReadPipe"); void *uh = base; FAILS("WinUsb_Initialize handle sai", init && init(INVALID_HANDLE_VALUE, &uh), ERROR_INVALID_HANDLE); T("handle ra NULL", !uh); FAILS("WinUsb_ReadPipe", rd && rd(NULL, 0x81, b, 8, &n, NULL), ERROR_INVALID_HANDLE);
}
static int wql(IWbemServices *s, const WCHAR *q, const WCHAR *prop, WCHAR *out) { // số dòng, và thuộc tính của dòng đầu
    IEnumWbemClassObject *e = NULL; IWbemClassObject *o; ULONG got; int n = 0; BSTR l = SysAllocString(L"WQL"), t = SysAllocString(q); if (IWbemServices_ExecQuery(s, l, t, 0x30, NULL, &e)) return -1;
    while (!IEnumWbemClassObject_Next(e, 1000, 1, &o, &got) && got) { VARIANT v; VariantInit(&v); if (!n++ && !IWbemClassObject_Get(o, prop, 0, &v, NULL, NULL)) { if (v.vt == VT_BSTR) wcscpy(out, v.bstrVal); else swprintf(out, 32, L"%ld", v.lVal); } VariantClear(&v); IWbemClassObject_Release(o); }
    IEnumWbemClassObject_Release(e); SysFreeString(l); SysFreeString(t); return n;
}
static void wmi(void) {
    IWbemLocator *l = NULL; IWbemServices *s = NULL; WCHAR v[600] = L""; CoInitializeEx(NULL, 0); BSTR ns = SysAllocString(L"ROOT\\CIMV2"); T("nối WMI", !CoCreateInstance(&CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemLocator, (void **)&l) && !IWbemLocator_ConnectServer(l, ns, NULL, NULL, NULL, 0, NULL, NULL, &s)); if (!s) return;
    T("PnPEntity", wql(s, L"SELECT * FROM Win32_PnPEntity", L"DeviceID", v) > 8 && wcschr(v, '\\')); T("PnPEntity có điều kiện", wql(s, L"SELECT * FROM Win32_PnPEntity WHERE PNPClass = 'DiskDrive' AND DeviceID LIKE 'SCSI%'", L"Name", v) == 1 && !wcscmp(v, L"Vigil Virtual Disk")); T("không dòng nào khớp", !wql(s, L"SELECT Name FROM Win32_PnPEntity WHERE DeviceID LIKE '%VID_DEAD%'", L"Name", v));
    T("PnPSignedDriver", wql(s, L"SELECT DriverVersion FROM Win32_PnPSignedDriver WHERE DeviceClass = 'Mouse'", L"DriverVersion", v) == 1 && !wcsncmp(v, L"10.", 3)); T("DiskDrive", wql(s, L"SELECT * FROM Win32_DiskDrive", L"Size", v) == 1 && _wtoi64(v) > 1 << 20); T("LogicalDisk", wql(s, L"SELECT * FROM Win32_LogicalDisk WHERE DriveType=3", L"DeviceID", v) == 1 && !wcscmp(v, L"C:")); T("SoundDevice", wql(s, L"SELECT * FROM Win32_SoundDevice", L"Name", v) == 1);
    T("SystemDriver hỏi được", wql(s, L"SELECT * FROM Win32_SystemDriver", L"Name", v) >= 0); SysFreeString(ns); IWbemServices_Release(s); IWbemLocator_Release(l);
}

int main(void) {
    SetConsoleOutputCP(65001); setvbuf(stdout, NULL, _IONBF, 0);
    overlapped(); disks(); afd_poll(); devices(); wmi();
    printf("thietbi: %d/%d\n", total - bad, total); return bad != 0;
}
