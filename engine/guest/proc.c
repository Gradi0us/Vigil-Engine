// Kiểm tra tiến trình con, ống, handle thừa kế, đối tượng và vùng nhớ có tên, job, cmd /c. Tự chạy lại chính mình với tham số để làm con.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>

static int total, bad;
static void check(int ok, const char *name, int line) {
    DWORD e = GetLastError(); total++;
    if (ok) printf("ok  %s\n", name); else { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); }
}
#define T(name, cond) check(!!(cond), name, __LINE__)
#define FAILS(name, call, err) do { SetLastError(0xdead); int r_ = !!(call); check(!r_ && GetLastError() == (err), name, __LINE__); } while (0)
static char exe[MAX_PATH];

static HANDLE start(const char *args, BOOL inherit, DWORD flags, STARTUPINFOA *si, PROCESS_INFORMATION *pi) {
    char line[2048]; STARTUPINFOA d = { sizeof d }; PROCESS_INFORMATION x; if (!pi) pi = &x;
    snprintf(line, sizeof line, "\"%s\" %s", exe, args);
    if (!CreateProcessA(NULL, line, NULL, NULL, inherit, flags, NULL, NULL, si ? si : &d, pi)) return NULL;
    if (pi == &x) CloseHandle(x.hThread);
    return pi->hProcess;
}
static DWORD finish(HANDLE p, DWORD ms) { DWORD code = 0xbad; if (!p || WaitForSingleObject(p, ms) || !GetExitCodeProcess(p, &code)) code = 0xbad; CloseHandle(p); return code; }
static DWORD run(const char *args) { return finish(start(args, FALSE, 0, NULL, NULL), 60000); }

// ---- các vai của tiến trình con ----
static int child(int n, char **v) {
    const char *k = v[1]; DWORD d;
    if (!strcmp(k, "ma")) ExitProcess(strtoul(v[2], NULL, 16));
    if (!strcmp(k, "loi")) { *(volatile int *)(ULONG_PTR)(n - 1) = 1; return 0; }
    if (!strcmp(k, "thamso")) return n == 6 && !strcmp(v[2], "a b") && !strcmp(v[3], "c\"d") && !strcmp(v[4], "\\\\e\\") && !strcmp(v[5], "") ? 77 : 1;
    if (!strcmp(k, "moitruong")) { char b[64] = ""; GetEnvironmentVariableA("VG_THU", b, sizeof b); return !strcmp(b, "tiếng Việt") && !getenv("VG_KHAC") ? 78 : 1; }
    if (!strcmp(k, "thumuc")) { char b[MAX_PATH]; GetCurrentDirectoryA(sizeof b, b); return !lstrcmpiA(b, "C:\\Windows\\Temp") ? 79 : 1; }
    if (!strcmp(k, "vang")) { int c; while ((c = getchar()) != EOF) putchar(c >= 'a' && c <= 'z' ? c - 32 : c); fprintf(stderr, "xong"); return 5; }
    if (!strcmp(k, "ghi")) { HANDLE h = (HANDLE)(ULONG_PTR)strtoull(v[2], NULL, 16); return WriteFile(h, "thua ke", 7, &d, NULL) && d == 7 ? 0 : (int)GetLastError(); }
    if (!strcmp(k, "su-kien")) { HANDLE a = OpenEventA(EVENT_ALL_ACCESS, FALSE, "VG-di"), b = OpenEventA(EVENT_ALL_ACCESS, FALSE, "Local\\VG-ve"); if (!a || !b) return 1; for (int i = 0; i < atoi(v[2]); i++) { if (WaitForSingleObject(a, 20000)) return 2; SetEvent(b); } return 0; }
    if (!strcmp(k, "giu-khoa")) { HANDLE m = OpenMutexA(MUTEX_ALL_ACCESS, FALSE, "VG-khoa"), e = OpenEventA(EVENT_ALL_ACCESS, FALSE, "VG-da-giu"); if (!m || WaitForSingleObject(m, 5000)) return 1; SetEvent(e); Sleep(60000); return 0; }
    if (!strcmp(k, "dem")) { HANDLE m = CreateMutexA(NULL, FALSE, "VG-dem"), f = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, "VG-nho"); volatile LONG *p = MapViewOfFile(f, FILE_MAP_ALL_ACCESS, 0, 0, 0); if (!p) return 1; for (int i = 0; i < 2000; i++) { WaitForSingleObject(m, INFINITE); p[1]++; ReleaseMutex(m); InterlockedIncrement(&p[2]); } return 0; }
    if (!strcmp(k, "khach")) {
        char b[256]; if (!WaitNamedPipeA("\\\\.\\pipe\\vg thu", 5000)) return 1;
        HANDLE p = CreateFileA("\\\\.\\pipe\\VG thu", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); DWORD m = PIPE_READMODE_MESSAGE; if (p == INVALID_HANDLE_VALUE) return 2;
        if (!SetNamedPipeHandleState(p, &m, NULL, NULL) || !WriteFile(p, "chao", 4, &d, NULL) || !WriteFile(p, "", 0, &d, NULL) || !WriteFile(p, "thong diep hai", 14, &d, NULL)) return 3;
        if (!ReadFile(p, b, sizeof b, &d, NULL) || d != 3 || memcmp(b, "mot", 3)) return 4;
        if (ReadFile(p, b, 2, &d, NULL) || GetLastError() != ERROR_MORE_DATA || d != 2 || !ReadFile(p, b + 2, 10, &d, NULL) || d != 1 || memcmp(b, "hai", 3)) return 5;
        CloseHandle(p); return 0;
    }
    if (!strcmp(k, "chau")) { HANDLE p = start("ngu", FALSE, 0, NULL, NULL); return p ? (int)finish(p, INFINITE) : 1; }
    if (!strcmp(k, "reg")) { HKEY r; if (RegCreateKeyA(HKEY_CURRENT_USER, "Software\\VigilCon", &r)) return 1; for (d = 0; d < 500; d++) { char t[16]; snprintf(t, sizeof t, "%s%lu", v[2], d); if (RegSetValueExA(r, t, 0, REG_DWORD, (BYTE *)&d, 4)) return 2; } return 0; }
    if (!strcmp(k, "ngu")) { Sleep(60000); return 0; }
    if (!strcmp(k, "me")) { PROCESSENTRY32 e = { sizeof e }; HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); DWORD me = GetCurrentProcessId(), want = strtoul(v[2], NULL, 10); for (BOOL ok = Process32First(s, &e); ok; ok = Process32Next(s, &e)) if (e.th32ProcessID == me) return e.th32ParentProcessID == want && !lstrcmpiA(e.szExeFile, strrchr(exe, '\\') + 1) ? 0 : 1; return 2; }
    return 99;
}

static void basics(void) {
    char a[64]; STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; DWORD d;
    T("mã thoát đủ 32 bit", run("ma 12345678") == 0x12345678 && run("ma 0") == 0 && run("ma c0000005") == 0xc0000005 && run("ma 100") == 0x100);
    T("con tự gây lỗi bộ nhớ", run("loi") == 0xc0000005);
    T("tham số có nháy và gạch chéo", run("thamso \"a b\" \"c\\\"d\" \\\\e\\ \"\"") == 77);
    static WCHAR env[] = L"VG_THU=tiếng Việt\0SystemRoot=C:\\Windows\0"; WCHAR we[MAX_PATH], line[MAX_PATH + 20]; STARTUPINFOW sw = { sizeof sw }; MultiByteToWideChar(CP_ACP, 0, exe, -1, we, MAX_PATH); swprintf(line, MAX_PATH + 20, L"x moitruong"); SetEnvironmentVariableA("VG_KHAC", "1");
    T("khối môi trường riêng", CreateProcessW(we, line, NULL, NULL, FALSE, CREATE_UNICODE_ENVIRONMENT, env, NULL, &sw, &pi) && finish(pi.hProcess, 60000) == 78); CloseHandle(pi.hThread); SetEnvironmentVariableA("VG_KHAC", NULL);
    snprintf(a, sizeof a, "x thumuc"); T("thư mục hiện tại của con", CreateProcessA(exe, a, NULL, NULL, FALSE, 0, NULL, "C:\\Windows\\Temp", &si, &pi) && finish(pi.hProcess, 60000) == 79); CloseHandle(pi.hThread);
    FAILS("EXE không có thật", CreateProcessA("C:\\khong\\co.exe", NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), ERROR_FILE_NOT_FOUND); snprintf(a, sizeof a, "khongco.exe 1 2"); FAILS("EXE trong dòng lệnh không có thật", CreateProcessA(NULL, a, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), ERROR_FILE_NOT_FOUND);
    HANDLE f = CreateFileA("C:\\hong.exe", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(f, a, 32, &d, NULL); CloseHandle(f); FAILS("tệp không phải EXE", CreateProcessA("C:\\hong.exe", NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), ERROR_BAD_EXE_FORMAT); DeleteFileA("C:\\hong.exe");
    HANDLE p = start("ngu", FALSE, 0, NULL, &pi); T("đang chạy", p && WaitForSingleObject(p, 50) == WAIT_TIMEOUT && GetExitCodeProcess(p, &d) && d == STILL_ACTIVE && GetProcessId(p) == pi.dwProcessId);
    HANDLE o = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pi.dwProcessId); T("OpenProcess", o && o != p && GetProcessId(o) == pi.dwProcessId); DWORD n = MAX_PATH; char path[MAX_PATH]; T("đường dẫn của tiến trình khác", QueryFullProcessImageNameA(o, 0, path, &n) && !lstrcmpiA(path, exe));
    T("TerminateProcess", TerminateProcess(o, 0xabcdef01) && WaitForSingleObject(p, 20000) == WAIT_OBJECT_0 && WaitForSingleObject(pi.hThread, 1000) == WAIT_OBJECT_0 && GetExitCodeProcess(p, &d) && d == 0xabcdef01 && WaitForSingleObject(o, 20000) == WAIT_OBJECT_0 && GetExitCodeProcess(o, &d) && d == 0xabcdef01); CloseHandle(o); CloseHandle(p); CloseHandle(pi.hThread); FAILS("OpenProcess tiến trình đã chết", OpenProcess(PROCESS_ALL_ACCESS, FALSE, pi.dwProcessId), ERROR_INVALID_PARAMETER);
    p = start("ma 55", FALSE, CREATE_SUSPENDED, NULL, &pi); T("CREATE_SUSPENDED", p && WaitForSingleObject(p, 300) == WAIT_TIMEOUT && ResumeThread(pi.hThread) == 1 && finish(p, 60000) == 0x55); CloseHandle(pi.hThread);
    snprintf(a, sizeof a, "me %lu", GetCurrentProcessId()); T("Toolhelp thấy mẹ và con", run(a) == 0);
    HANDLE many[20]; int good = 0; for (int i = 0; i < 20; i++) { snprintf(a, sizeof a, "ma 7000%04x", i); many[i] = start(a, FALSE, 0, NULL, NULL); } T("20 con cùng lúc", WaitForMultipleObjects(20, many, TRUE, 100000) != WAIT_TIMEOUT); for (int i = 0; i < 20; i++) { GetExitCodeProcess(many[i], &d); good += d == 0x70000000u + (DWORD)i; CloseHandle(many[i]); } T("đủ 20 mã thoát", good == 20);
}

static void pipes(void) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; HANDLE ir, iw, or_, ow, er, ew; char b[512]; DWORD n, k = 0, left;
    CreatePipe(&ir, &iw, &sa, 0); CreatePipe(&or_, &ow, &sa, 0); CreatePipe(&er, &ew, &sa, 0); SetHandleInformation(iw, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(or_, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(er, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si = { sizeof si }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = ir; si.hStdOutput = ow; si.hStdError = ew;
    HANDLE p = start("vang", TRUE, 0, &si, NULL); CloseHandle(ir); CloseHandle(ow); CloseHandle(ew);
    T("ghi vào stdin của con", p && WriteFile(iw, "xin chao vigil\n", 15, &n, NULL) && n == 15); CloseHandle(iw);
    while (k < sizeof b - 1 && ReadFile(or_, b + k, sizeof b - 1 - k, &n, NULL) && n) k += n;
    b[k] = 0; T("đọc stdout của con tới hết", !strncmp(b, "XIN CHAO VIGIL", 14) && GetLastError() == ERROR_BROKEN_PIPE); for (k = 0; k < sizeof b - 1 && ReadFile(er, b + k, sizeof b - 1 - k, &n, NULL) && n;) k += n;
    T("stderr đi riêng", k >= 4 && !memcmp(b + k - 4, "xong", 4)); // máy chạy qua qemu có thể in thêm cảnh báo ở trước T("mã thoát của con", finish(p, 60000) == 5); CloseHandle(or_); CloseHandle(er);
    CreatePipe(&ir, &iw, NULL, 0); WriteFile(iw, "abcdef", 6, &n, NULL); T("PeekNamedPipe xem trước", PeekNamedPipe(ir, b, 3, &n, &left, NULL) && n == 3 && left == 6 && !memcmp(b, "abc", 3) && ReadFile(ir, b, 6, &n, NULL) && n == 6); CloseHandle(iw); FAILS("đầu kia đã đóng", PeekNamedPipe(ir, NULL, 0, NULL, &left, NULL), ERROR_BROKEN_PIPE); CloseHandle(ir);
    // handle tệp thừa kế, đúng số cũ
    HANDLE f = CreateFileA("C:\\thuake.txt", GENERIC_READ | GENERIC_WRITE, 0, &sa, CREATE_ALWAYS, 0, NULL); snprintf(b, sizeof b, "ghi %llx", (unsigned long long)(ULONG_PTR)f); T("con ghi vào handle thừa kế", finish(start(b, TRUE, 0, NULL, NULL), 60000) == 0); SetFilePointer(f, 0, NULL, FILE_BEGIN); T("mẹ đọc lại", ReadFile(f, b, 32, &n, NULL) && n == 7 && !memcmp(b, "thua ke", 7)); snprintf(b, sizeof b, "ghi %llx", (unsigned long long)(ULONG_PTR)f); T("không thừa kế thì handle vô nghĩa ở con", finish(start(b, FALSE, 0, NULL, NULL), 60000) == ERROR_INVALID_HANDLE);
    // chỉ thừa kế những handle được kể tên
    HANDLE g = CreateFileA("C:\\thuake2.txt", GENERIC_WRITE, 0, &sa, CREATE_ALWAYS, 0, NULL); SIZE_T sz = 0; InitializeProcThreadAttributeList(NULL, 1, 0, &sz); STARTUPINFOEXA sx = { { sizeof sx } }; sx.lpAttributeList = malloc(sz); InitializeProcThreadAttributeList(sx.lpAttributeList, 1, 0, &sz); T("UpdateProcThreadAttribute", UpdateProcThreadAttribute(sx.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &g, sizeof g, NULL, NULL));
    snprintf(b, sizeof b, "ghi %llx", (unsigned long long)(ULONG_PTR)g); T("trong danh sách thì có", finish(start(b, TRUE, EXTENDED_STARTUPINFO_PRESENT, &sx.StartupInfo, NULL), 60000) == 0); snprintf(b, sizeof b, "ghi %llx", (unsigned long long)(ULONG_PTR)f); T("ngoài danh sách thì không", finish(start(b, TRUE, EXTENDED_STARTUPINFO_PRESENT, &sx.StartupInfo, NULL), 60000) == ERROR_INVALID_HANDLE); CloseHandle(f); CloseHandle(g); DeleteFileA("C:\\thuake.txt"); DeleteFileA("C:\\thuake2.txt");
}

static DWORD WINAPI late_client(void *x) { (void)x; DWORD n; Sleep(200); HANDLE p = CreateFileA("\\\\.\\pipe\\vg-cho", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); if (p == INVALID_HANDLE_VALUE) return 1; Sleep(200); WriteFile(p, "muon", 4, &n, NULL); Sleep(200); CloseHandle(p); return 0; }
static void named_pipes(void) {
    char b[256]; DWORD n, left, msg;
    FAILS("ống không có thật", CreateFileA("\\\\.\\pipe\\khong co", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_FILE_NOT_FOUND); FAILS("chờ ống không có thật", WaitNamedPipeA("\\\\.\\pipe\\khong co", 10), ERROR_FILE_NOT_FOUND);
    HANDLE p = CreateNamedPipeA("\\\\.\\pipe\\vg thu", PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 4096, 4096, 0, NULL); T("CreateNamedPipe", p != INVALID_HANDLE_VALUE); FAILS("quá số bản cho phép", CreateNamedPipeA("\\\\.\\pipe\\VG THU", PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE, 1, 0, 0, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_PIPE_BUSY);
    HANDLE c = start("khach", FALSE, 0, NULL, NULL); T("khách nối vào", ConnectNamedPipe(p, NULL) || GetLastError() == ERROR_PIPE_CONNECTED); T("thông điệp thứ nhất", ReadFile(p, b, sizeof b, &n, NULL) && n == 4 && !memcmp(b, "chao", 4)); T("thông điệp rỗng", ReadFile(p, b, sizeof b, &n, NULL) && n == 0);
    while (PeekNamedPipe(p, b, 6, &n, &left, &msg) && !n) Sleep(1);
    T("xem trước một thông điệp", n == 6 && !memcmp(b, "thong ", 6) && msg == 8); T("đọc thiếu chỗ: ERROR_MORE_DATA", !ReadFile(p, b, 5, &n, NULL) && GetLastError() == ERROR_MORE_DATA && n == 5 && ReadFile(p, b, sizeof b, &n, NULL) && n == 9 && !memcmp(b, " diep hai", 9)); T("trả lời", WriteFile(p, "mot", 3, &n, NULL) && WriteFile(p, "hai", 3, &n, NULL) && FlushFileBuffers(p)); T("khách xong", finish(c, 60000) == 0); FAILS("khách đã đi", ReadFile(p, b, sizeof b, &n, NULL), ERROR_BROKEN_PIPE); T("DisconnectNamedPipe", DisconnectNamedPipe(p)); CloseHandle(p);
    // không chờ, trong cùng tiến trình
    OVERLAPPED o = { 0 }; o.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); p = CreateNamedPipeA("\\\\.\\pipe\\vg-cho", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, 4, 4096, 4096, 0, NULL); HANDLE io = CreateIoCompletionPort(p, NULL, 42, 0), t = CreateThread(NULL, 0, late_client, NULL, 0, NULL); ULONG_PTR key; OVERLAPPED *done;
    T("ConnectNamedPipe không chờ", !ConnectNamedPipe(p, &o) && GetLastError() == ERROR_IO_PENDING && !HasOverlappedIoCompleted(&o)); T("sự kiện báo có khách", WaitForSingleObject(o.hEvent, 10000) == 0 && GetOverlappedResult(p, &o, &n, FALSE)); T("cổng hoàn tất nhận gói", GetQueuedCompletionStatus(io, &n, &key, &done, 1000) && key == 42 && done == &o);
    ResetEvent(o.hEvent); T("đọc không chờ", !ReadFile(p, b, 16, NULL, &o) && GetLastError() == ERROR_IO_PENDING); T("GetOverlappedResult có chờ", GetOverlappedResult(p, &o, &n, TRUE) && n == 4 && !memcmp(b, "muon", 4) && GetQueuedCompletionStatus(io, &n, &key, &done, 1000) && n == 4); ResetEvent(o.hEvent); T("đọc treo rồi khách đi", !ReadFile(p, b, 16, NULL, &o) && GetLastError() == ERROR_IO_PENDING && !GetOverlappedResult(p, &o, &n, TRUE) && GetLastError() == ERROR_BROKEN_PIPE);
    FAILS("cổng báo việc hỏng", GetQueuedCompletionStatus(io, &n, &key, &done, 1000), ERROR_BROKEN_PIPE); DisconnectNamedPipe(p); T("hủy việc đang treo", !ConnectNamedPipe(p, &o) && GetLastError() == ERROR_IO_PENDING && CancelIoEx(p, &o) && !GetOverlappedResult(p, &o, &n, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED); WaitForSingleObject(t, INFINITE); CloseHandle(t); CloseHandle(p); CloseHandle(io); CloseHandle(o.hEvent);
    // thông điệp lớn hơn bộ đệm của máy, ghi không chờ
    p = CreateNamedPipeA("\\\\.\\pipe\\vg-lon", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE, 1, 0, 0, 0, NULL); HANDLE q = CreateFileA("\\\\.\\pipe\\vg-lon", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); ConnectNamedPipe(p, NULL); char *big = malloc(1 << 20), *got = malloc(1 << 20); for (int i = 0; i < 1 << 20; i++) big[i] = (char)(i * 7 ^ i >> 9);
    memset(&o, 0, sizeof o); o.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); T("ghi 1 MB không giữ người gọi", !WriteFile(p, big, 1 << 20, NULL, &o) && GetLastError() == ERROR_IO_PENDING); DWORD k = 0; while (k < 1 << 20 && ReadFile(q, got + k, (1 << 20) - k, &n, NULL) && n) k += n; T("1 MB nguyên vẹn", k == 1 << 20 && !memcmp(big, got, 1 << 20) && GetOverlappedResult(p, &o, &n, TRUE) && n == 1 << 20); CloseHandle(p); CloseHandle(q); CloseHandle(o.hEvent); free(big); free(got);
}

static void shared(void) {
    HANDLE a = CreateEventA(NULL, FALSE, FALSE, "VG-di"), b = CreateEventA(NULL, FALSE, FALSE, "VG-ve"); enum { ROUNDS = 3000 }; char s[64];
    HANDLE again = CreateEventA(NULL, FALSE, FALSE, "Global\\VG-di"); T("mở lại cùng tên", again && GetLastError() == ERROR_ALREADY_EXISTS); CloseHandle(again); FAILS("cùng tên khác loại", CreateMutexA(NULL, FALSE, "VG-di"), ERROR_INVALID_HANDLE); FAILS("tên có phân biệt hoa thường", OpenEventA(EVENT_ALL_ACCESS, FALSE, "vg-di"), ERROR_FILE_NOT_FOUND);
    snprintf(s, sizeof s, "su-kien %d", ROUNDS); HANDLE p = start(s, FALSE, 0, NULL, NULL); int ok = 0; for (int i = 0; i < ROUNDS; i++) { SetEvent(a); if (WaitForSingleObject(b, 20000)) break; ok++; } T("chuyền event qua lại 3.000 lượt", ok == ROUNDS && finish(p, 60000) == 0); CloseHandle(a); CloseHandle(b); FAILS("handle cuối đóng thì tên mất", OpenEventA(EVENT_ALL_ACCESS, FALSE, "VG-ve"), ERROR_FILE_NOT_FOUND);
    HANDLE m = CreateMutexA(NULL, FALSE, "VG-khoa"), e = CreateEventA(NULL, TRUE, FALSE, "VG-da-giu"); p = start("giu-khoa", FALSE, 0, NULL, NULL); T("con giữ khóa", WaitForSingleObject(e, 30000) == 0 && WaitForSingleObject(m, 100) == WAIT_TIMEOUT); TerminateProcess(p, 1); T("con bị giết khi giữ khóa: WAIT_ABANDONED", WaitForSingleObject(m, 20000) == WAIT_ABANDONED && ReleaseMutex(m)); FAILS("nhả lần nữa", ReleaseMutex(m), ERROR_NOT_OWNER); finish(p, 20000); CloseHandle(m); CloseHandle(e);
    HANDLE f = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 100000, "VG-nho"); volatile LONG *v = MapViewOfFile(f, FILE_MAP_ALL_ACCESS, 0, 0, 0); m = CreateMutexA(NULL, FALSE, "VG-dem"); T("vùng nhớ có tên", v && v[1] == 0); HANDLE k[4]; for (int i = 0; i < 4; i++) k[i] = start("dem", FALSE, 0, NULL, NULL); int good = 0; for (int i = 0; i < 4; i++) good += finish(k[i], 100000) == 0; T("bốn con cộng dồn dưới khóa chung", good == 4 && v[1] == 8000 && v[2] == 8000);
    HANDLE g = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 100000, "VG-nho"); T("vùng nhớ đã có", g && GetLastError() == ERROR_ALREADY_EXISTS); CloseHandle(g); UnmapViewOfFile((void *)v); CloseHandle(f); CloseHandle(m); FAILS("vùng nhớ đã mất tên", OpenFileMappingA(FILE_MAP_READ, FALSE, "VG-nho"), ERROR_FILE_NOT_FOUND);
    HANDLE sem = CreateSemaphoreA(NULL, 1, 3, "VG-den"), mix[2] = { sem, CreateEventA(NULL, TRUE, FALSE, NULL) }; LONG old; T("semaphore có tên", WaitForSingleObject(sem, 0) == 0 && WaitForSingleObject(sem, 10) == WAIT_TIMEOUT && ReleaseSemaphore(sem, 2, &old) && old == 0); FAILS("quá mức tối đa", ReleaseSemaphore(sem, 2, NULL), ERROR_TOO_MANY_POSTS);
    T("chờ một trong hai loại", WaitForMultipleObjects(2, mix, FALSE, 0) == WAIT_OBJECT_0 && WaitForMultipleObjects(2, mix, TRUE, 30) == WAIT_TIMEOUT); SetEvent(mix[1]); T("chờ cả hai", WaitForMultipleObjects(2, mix, TRUE, 1000) == WAIT_OBJECT_0 && WaitForSingleObject(sem, 0) == WAIT_TIMEOUT); CloseHandle(sem); CloseHandle(mix[1]);
}

static void registry(void) {
    HKEY k; DWORD n, d = 0, seen = 0; RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\VigilCon"); RegCreateKeyA(HKEY_CURRENT_USER, "Software\\VigilCon", &k); HANDLE e = CreateEventA(NULL, TRUE, FALSE, NULL); RegNotifyChangeKeyValue(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, e, TRUE);
    HANDLE p[3] = { start("reg a", FALSE, 0, NULL, NULL), start("reg b", FALSE, 0, NULL, NULL), start("reg c", FALSE, 0, NULL, NULL) }; T("tiến trình khác ghi registry thì được báo", WaitForSingleObject(e, 30000) == 0); int good = 0; for (int i = 0; i < 3; i++) good += finish(p[i], 60000) == 0;
    for (int i = 0; i < 1500; i++) { char t[16]; snprintf(t, sizeof t, "%c%d", "abc"[i / 500], i % 500); n = 4; seen += RegGetValueA(k, NULL, t, RRF_RT_DWORD, NULL, &d, &n) == 0 && d == (DWORD)i % 500; } T("ba con cùng ghi 1.500 giá trị, không mất cái nào", good == 3 && seen == 1500); RegCloseKey(k); CloseHandle(e); RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\VigilCon");
}

static void jobs_and_cmd(void) {
    PROCESS_INFORMATION pi; JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = { 0 }; HANDLE j = CreateJobObjectA(NULL, NULL); li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; T("SetInformationJobObject", SetInformationJobObject(j, JobObjectExtendedLimitInformation, &li, sizeof li)); HANDLE p = start("ngu", FALSE, 0, NULL, &pi); BOOL in = FALSE; T("AssignProcessToJobObject", AssignProcessToJobObject(j, p) && IsProcessInJob(p, NULL, &in) && in); CloseHandle(j); T("đóng job thì con chết", WaitForSingleObject(p, 20000) == WAIT_OBJECT_0); CloseHandle(p); CloseHandle(pi.hThread);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; HANDLE r, w; char b[512], line[1024]; DWORD n, k = 0; STARTUPINFOA si = { sizeof si }; CreatePipe(&r, &w, &sa, 0); SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0); si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = w; si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    strcpy(line, "cmd.exe /c echo xin chao & set A=5& exit 3"); T("cmd /c echo", CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)); CloseHandle(w); while (k < 500 && ReadFile(r, b + k, 500 - k, &n, NULL) && n) k += n; b[k] = 0; T("chữ và mã thoát của cmd", finish(pi.hProcess, 60000) == 3 && strstr(b, "xin chao")); CloseHandle(pi.hThread); CloseHandle(r);
    HANDLE f = CreateFileA("C:\\thu.bat", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); snprintf(line, sizeof line, "@echo off\r\nset M=%%1\r\nif not \"%%M%%\"==\"hai\" goto sai\r\ncall \"%s\" ma 9\r\nif errorlevel 9 echo dung> C:\\thu.txt\r\nif exist \"%%~dp0thu.txt\" exit /b 21\r\n:sai\r\nexit /b 1\r\n", exe); WriteFile(f, line, (DWORD)strlen(line), &n, NULL); CloseHandle(f);
    strcpy(line, "C:\\thu.bat hai"); STARTUPINFOA s2 = { sizeof s2 }; T("tệp .bat", CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &s2, &pi) && finish(pi.hProcess, 60000) == 21); CloseHandle(pi.hThread); f = CreateFileA("C:\\thu.txt", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); T("chuyển hướng ra tệp", f != INVALID_HANDLE_VALUE && ReadFile(f, b, 10, &n, NULL) && n >= 4 && !memcmp(b, "dung", 4)); CloseHandle(f); DeleteFileA("C:\\thu.bat"); DeleteFileA("C:\\thu.txt");
}

int main(int n, char **v) {
    GetModuleFileNameA(NULL, exe, sizeof exe);
    if (n > 1) return child(n, v);
    setvbuf(stdout, NULL, _IONBF, 0);
    basics(); pipes(); named_pipes(); shared(); registry(); jobs_and_cmd();
    printf("proc: %d phép thử, %d sai\n", total, bad); return bad;
}
