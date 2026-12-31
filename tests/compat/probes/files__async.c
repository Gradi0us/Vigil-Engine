// Vào ra bất đồng bộ trên tệp: OVERLAPPED và sự kiện, hàm hoàn tất, cổng hoàn tất, đọc rải ghi gom, khoá vùng.
#include "../probe.h"
#include <stdarg.h>

// Được thì chỉ in 1; hỏng thì in kèm mã lỗi (mã còn sót sau một lần thành công không có ý nghĩa).
#define B(name, expr) do { SetLastError(P_UNSET); int r_ = !!(expr); DWORD e_ = GetLastError(); \
    if (r_) printf("%s = 1\n", name); else if (e_ == P_UNSET) printf("%s = 0 | -\n", name); else printf("%s = 0 | %lu\n", name, (unsigned long)e_); } while (0)
#define VALID(h) ((h) != INVALID_HANDLE_VALUE)
static const char *nm(const char *f, ...) { // ghép tên dòng; dùng xoay vòng tám vùng đệm
    static char b[8][160]; static int i; va_list a; char *o = b[i++ & 7];
    va_start(a, f); _vsnprintf(o, 159, f, a); va_end(a); o[159] = 0; return o;
}
static volatile LONG until_; // canh giờ: một lời gọi bị treo thì kết thúc tiến trình thay vì treo cả lượt chạy
static DWORD WINAPI guard_main(void *p) { (void)p; for (;;) { Sleep(200); if ((LONG)(GetTickCount() - (DWORD)until_) > 0) { printf("#skip rest of the section, timed out\n"); TerminateProcess(GetCurrentProcess(), 3); } } }
static void guard(int seconds) { static int on; until_ = (LONG)(GetTickCount() + seconds * 1000); if (!on) { HANDLE t = CreateThread(NULL, 0, guard_main, NULL, 0, NULL); on = 1; if (t) CloseHandle(t); } }
// Mở rồi đóng ngay: được hay không và mã lỗi (CreateFile đặt mã cả khi được)
#define OPEN(name, expr) do { SetLastError(P_UNSET); HANDLE h_ = (expr); DWORD e_ = GetLastError(); \
    printf("%s = %d | %lu\n", name, VALID(h_), (unsigned long)e_); if (VALID(h_)) CloseHandle(h_); } while (0)
static HANDLE op(const char *p, DWORD access, DWORD share, DWORD disp, DWORD flags) { return CreateFileA(p, access, share, NULL, disp, flags, NULL); }
static void put(const char *p, const char *s) { DWORD n; HANDLE h = op(p, GENERIC_WRITE, 7, CREATE_ALWAYS, 0); if (VALID(h)) { WriteFile(h, s, (DWORD)strlen(s), &n, NULL); CloseHandle(h); } }
static void slurp(const char *name, const char *p) { // nội dung tệp, tối đa 199 byte, ký tự lạ in dạng \u
    unsigned char b[200]; wchar_t w[200]; DWORD n = 0, i; HANDLE h = op(p, GENERIC_READ, 7, OPEN_EXISTING, 0);
    if (!VALID(h)) { printf("%s : (none)\n", name); return; }
    if (!ReadFile(h, b, 199, &n, NULL)) n = 0;
    for (i = 0; i < n; i++) w[i] = b[i] ? b[i] : 1; // byte 0 in thành \u0001 để không cắt chuỗi
    w[n] = 0; CloseHandle(h); P_WSTR(name, w);
}
static int exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static void rmtree(const wchar_t *d) { // d đã có tiền tố, để xoá được cả tên lạ
    WIN32_FIND_DATAW f; size_t cap = wcslen(d) + 300; wchar_t *p = (wchar_t *)malloc(cap * 2); HANDLE h;
    if (!p) return;
    _snwprintf(p, cap, L"%s\\*", d); p[cap - 1] = 0;
    h = FindFirstFileW(p, &f);
    if (VALID(h)) {
        do {
            if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
            _snwprintf(p, cap, L"%s\\%s", d, f.cFileName); p[cap - 1] = 0;
            SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) rmtree(p);
            else if (!DeleteFileW(p)) RemoveDirectoryW(p);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    SetFileAttributesW(d, FILE_ATTRIBUTE_NORMAL); RemoveDirectoryW(d); free(p);
}
static wchar_t work[1024];
static void enter(const char *d) { // mỗi mục làm việc trong một thư mục riêng, dọn trước và sau
    guard(60); wchar_t w[64]; MultiByteToWideChar(CP_ACP, 0, d, -1, w, 64); wcscpy(work, L"\\\\?\\"); GetFullPathNameW(w, 1000, work + 4, NULL);
    rmtree(work); CreateDirectoryA(d, NULL); if (!SetCurrentDirectoryA(d)) printf("#skip setup\n");
}
static void leave(void) { SetCurrentDirectoryA(".."); rmtree(work); }

typedef struct { DWORD err, got; } Aio;
static Aio aio(HANDLE h, int wr, void *b, DWORD n, ULONGLONG at, HANDLE ev, OVERLAPPED *o) { // xong ngay hay xong sau đều cho cùng một kết quả
    Aio r = { 0, 0 }; memset(o, 0, sizeof *o); o->Offset = (DWORD)at; o->OffsetHigh = (DWORD)(at >> 32); o->hEvent = ev;
    SetLastError(0); BOOL ok = wr ? WriteFile(h, b, n, NULL, o) : ReadFile(h, b, n, NULL, o); DWORD e = GetLastError();
    if (!ok && e != ERROR_IO_PENDING) { r.err = e; r.got = (DWORD)o->InternalHigh; return r; }
    if (!GetOverlappedResult(h, o, &r.got, TRUE)) r.err = GetLastError();
    return r;
}
static void say(const char *name, Aio r) { printf("%s = %lu | %lu\n", name, r.got, r.err); }

static void t_overlapped(void) {
    enter("vpf_ov"); HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED), ev = CreateEventA(NULL, TRUE, FALSE, NULL); OVERLAPPED o; char b[64] = { 0 }; DWORD n;
    say("write 10", aio(h, 1, "0123456789", 10, 0, ev, &o)); P_NUM("event set", WaitForSingleObject(ev, 1000)); P_HR("Internal after success", o.Internal); P_NUM("InternalHigh", o.InternalHigh); B("HasOverlappedIoCompleted", HasOverlappedIoCompleted(&o));
    say("read 4 at 3", aio(h, 0, b, 4, 3, ev, &o)); P_HEX("data", b, 4); say("read across the end", aio(h, 0, b, 20, 6, ev, &o)); say("read at the end", aio(h, 0, b, 4, 10, NULL, &o)); say("read past the end", aio(h, 0, b, 4, 5000, NULL, &o)); say("read 0 bytes", aio(h, 0, b, 0, 2, NULL, &o));
    say("write past the end", aio(h, 1, "xy", 2, 20, NULL, &o)); say("append with -1", aio(h, 1, "!!", 2, ~0ull, NULL, &o)); say("read the tail", aio(h, 0, b, 40, 18, NULL, &o)); P_HEX("tail", b, 6);
    B("ReadFile without OVERLAPPED", ReadFile(h, b, 1, &n, NULL)); B("WriteFile without OVERLAPPED", WriteFile(h, b, 1, &n, NULL)); P_NUM("position never moves", SetFilePointer(h, 0, NULL, FILE_CURRENT)); P_NUM("SetFilePointer still works", SetFilePointer(h, 5, NULL, FILE_BEGIN)); B("SetEndOfFile uses it", SetEndOfFile(h)); P_NUM("size", GetFileSize(h, NULL));
    say("negative offset", aio(h, 0, b, 4, 0xFFFFFFFF00000000ull, NULL, &o)); say("bad buffer", aio(h, 0, (void *)(ULONG_PTR)16, 4, 0, NULL, &o));
    // sự kiện được tắt lúc bắt đầu và bật lúc xong
    SetEvent(ev); say("event was set before", aio(h, 0, b, 2, 0, ev, &o)); P_NUM("event afterwards", WaitForSingleObject(ev, 0)); ResetEvent(ev); say("failing read keeps event", aio(h, 0, b, 2, 900, ev, &o)); P_NUM("event after end of file", WaitForSingleObject(ev, 50));
    HANDLE au = CreateEventA(NULL, FALSE, FALSE, NULL); say("auto reset event", aio(h, 0, b, 2, 0, au, &o)); CloseHandle(au);
    memset(&o, 0, sizeof o); o.Internal = 0x103; n = 9; B("GetOverlappedResult pending", GetOverlappedResult(h, &o, &n, FALSE)); o.hEvent = ev; ResetEvent(ev); B("GetOverlappedResultEx timeout", GetOverlappedResultEx(h, &o, &n, 20, FALSE)); B("GetOverlappedResultEx zero", GetOverlappedResultEx(h, &o, &n, 0, FALSE));
    o.Internal = 0xC0000011; o.InternalHigh = 3; B("GetOverlappedResult end of file status", GetOverlappedResult(h, &o, &n, FALSE)); o.Internal = 0x80000005; B("GetOverlappedResult buffer overflow status", GetOverlappedResult(h, &o, &n, FALSE)); P_NUM("bytes still reported", n); o.Internal = 0; B("GetOverlappedResult success status", GetOverlappedResult(h, &o, &n, FALSE));
    B("CancelIoEx nothing pending", CancelIoEx(h, NULL)); B("CancelIoEx unknown request", CancelIoEx(h, &o)); B("CancelIo nothing pending", CancelIo(h)); B("CancelSynchronousIo idle thread", CancelSynchronousIo(GetCurrentThread())); CloseHandle(h);
    // nhiều lượt đọc cùng lúc, như trình nạp tài nguyên
    h = op("big", GENERIC_READ | GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED); static unsigned char big[16][4096]; OVERLAPPED m[16]; HANDLE es[16]; int good = 0, pend = 0, right = 0;
    for (int i = 0; i < 16; i++) { memset(big[i], 'a' + i, 4096); aio(h, 1, big[i], 4096, (ULONGLONG)i * 4096, NULL, &o); es[i] = CreateEventA(NULL, TRUE, FALSE, NULL); }
    memset(big, 0, sizeof big);
    for (int i = 0; i < 16; i++) { memset(&m[i], 0, sizeof m[i]); m[i].Offset = (DWORD)(15 - i) * 4096; m[i].hEvent = es[i]; if (ReadFile(h, big[i], 4096, NULL, &m[i])) good++; else if (GetLastError() == ERROR_IO_PENDING) pend++; }
    P_NUM("16 reads accepted", good + pend); P_NUM("wait for all", WaitForMultipleObjects(16, es, TRUE, 3000)); for (int i = 0; i < 16; i++) { right += GetOverlappedResult(h, &m[i], &n, FALSE) && n == 4096 && big[i][0] == 'a' + 15 - i && big[i][4095] == 'a' + 15 - i; CloseHandle(es[i]); } P_NUM("16 reads right", right);
    CloseHandle(h); CloseHandle(ev); leave();
}

static struct { int n; DWORD err, got; OVERLAPPED *o; HANDLE ev; DWORD tid; } cb;
static VOID CALLBACK done(DWORD e, DWORD n, OVERLAPPED *o) { cb.n++; cb.err = e; cb.got = n; cb.o = o; cb.ev = o->hEvent; cb.tid = GetCurrentThreadId(); }
static void ex(const char *name, HANDLE h, int wr, void *b, DWORD n, DWORD at) {
    OVERLAPPED o; memset(&o, 0, sizeof o); memset(&cb, 0, sizeof cb); o.Offset = at; o.hEvent = (HANDLE)(ULONG_PTR)0x1234; SetLastError(P_UNSET);
    BOOL r = wr ? WriteFileEx(h, b, n, &o, done) : ReadFileEx(h, b, n, &o, done); DWORD e = GetLastError(); printf("%s = %d | %ld\n", name, r, r ? 0L : (long)e); P_NUM(nm("%s before waiting", name), cb.n);
    P_NUM(nm("%s SleepEx", name), SleepEx(r ? 1000 : 30, TRUE)); printf("%s callback = %d err %lu bytes %lu same %d event %d thread %d\n", name, cb.n, cb.err, cb.got, cb.o == &o, cb.ev == (HANDLE)(ULONG_PTR)0x1234, cb.tid == GetCurrentThreadId());
}
static void t_completion_routine(void) {
    enter("vpf_apc"); HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED); char b[32] = { 0 };
    ex("WriteFileEx", h, 1, "hello world", 11, 0); ex("ReadFileEx", h, 0, b, 5, 6); P_HEX("ReadFileEx data", b, 5); ex("ReadFileEx short", h, 0, b, 32, 8); ex("ReadFileEx at the end", h, 0, b, 4, 11); ex("ReadFileEx no bytes", h, 0, b, 0, 0);
    OVERLAPPED o[3]; memset(o, 0, sizeof o); memset(&cb, 0, sizeof cb); for (int i = 0; i < 3; i++) { o[i].Offset = i; ReadFileEx(h, b + i, 1, &o[i], done); } int sleeps = 0; while (cb.n < 3 && sleeps < 5 && SleepEx(500, TRUE) == WAIT_IO_COMPLETION) sleeps++; P_NUM("three requests three callbacks", cb.n);
    memset(&cb, 0, sizeof cb); HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL); ReadFileEx(h, b, 1, &o[0], done); P_NUM("WaitForSingleObjectEx alertable", WaitForSingleObjectEx(ev, 1000, TRUE)); P_NUM("callback ran", cb.n); ReadFileEx(h, b, 1, &o[0], done); Sleep(30); P_NUM("plain Sleep does not run it", cb.n); SleepEx(200, TRUE); P_NUM("later it runs", cb.n); CloseHandle(ev); CloseHandle(h);
    h = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0); ex("ReadFileEx on synchronous handle", h, 0, b, 5, 0); ex("WriteFileEx on read handle", h, 1, b, 5, 0); CloseHandle(h); leave();
}

static void take(const char *name, HANDLE port, DWORD ms, OVERLAPPED *want) {
    DWORD n = 77; ULONG_PTR k = 77; OVERLAPPED *o = (OVERLAPPED *)1; SetLastError(P_UNSET); BOOL r = GetQueuedCompletionStatus(port, &n, &k, &o, ms); DWORD e = GetLastError();
    printf("%s = %d | %ld\n", name, r, r ? 0L : (long)e); printf("%s packet : ov %s bytes %lu key %lu\n", name, !o ? "null" : o == want ? "same" : "other", o ? n : 0, o ? (unsigned long)k : 0);
}
static DWORD WINAPI close_late(void *p) { Sleep(60); CloseHandle((HANDLE)p); return 0; }
static void t_iocp(void) {
    enter("vpf_iocp"); HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED), port, s; OVERLAPPED o; char b[32]; DWORD n; ULONG_PTR k; OVERLAPPED *po;
    B("create port with file", port = CreateIoCompletionPort(h, NULL, 42, 0)); if (!port) { P_SKIP("iocp"); CloseHandle(h); leave(); return; }
    take("empty port", port, 0, NULL); take("empty port 20 ms", port, 20, NULL); memset(&o, 0, sizeof o); WriteFile(h, "0123456789", 10, NULL, &o); take("write", port, 1000, &o); memset(&o, 0, sizeof o); o.Offset = 4; ReadFile(h, b, 32, NULL, &o); take("short read", port, 1000, &o); P_HR("status in OVERLAPPED", o.Internal);
    memset(&o, 0, sizeof o); o.Offset = 400; SetLastError(0); BOOL r = ReadFile(h, b, 4, NULL, &o); DWORD e = GetLastError(); B("read at the end fails or waits", !r && (e == ERROR_HANDLE_EOF || e == ERROR_IO_PENDING)); if (e == ERROR_IO_PENDING) take("eof packet", port, 1000, &o); else take("no packet after an immediate failure", port, 30, &o);
    HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL); memset(&o, 0, sizeof o); o.hEvent = (HANDLE)((ULONG_PTR)ev | 1); ReadFile(h, b, 4, NULL, &o); P_NUM("event with low bit", WaitForSingleObject(ev, 1000)); take("low bit suppresses the packet", port, 30, &o);
    B("same file again", CreateIoCompletionPort(h, port, 43, 0)); s = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0); B("synchronous file", CreateIoCompletionPort(s, port, 44, 0)); CloseHandle(s); B("event as file", CreateIoCompletionPort(ev, port, 44, 0)); B("bad port handle", CreateIoCompletionPort(h, ev, 44, 0)); HANDLE p2 = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1); B("port without a file", p2); B("port given with no file", CreateIoCompletionPort(INVALID_HANDLE_VALUE, p2, 0, 1)); CloseHandle(p2);
    B("post", PostQueuedCompletionStatus(port, 5, 6, NULL)); n = 77; k = 77; po = &o; SetLastError(P_UNSET); B("posted packet with null OVERLAPPED", GetQueuedCompletionStatus(port, &n, &k, &po, 100)); printf("posted values = %lu %lu %d\n", n, (unsigned long)k, po == NULL);
    for (int i = 0; i < 5; i++) PostQueuedCompletionStatus(port, i, 100 + i, (OVERLAPPED *)(ULONG_PTR)(i + 16)); OVERLAPPED_ENTRY en[8]; memset(en, 0, sizeof en); ULONG got = 0; B("GetQueuedCompletionStatusEx 3", GetQueuedCompletionStatusEx(port, en, 3, &got, 100, FALSE)); P_NUM("removed", got); printf("order = %lu %lu %lu\n", (unsigned long)en[0].lpCompletionKey, (unsigned long)en[1].lpCompletionKey, (unsigned long)en[2].lpCompletionKey);
    B("GetQueuedCompletionStatusEx rest", GetQueuedCompletionStatusEx(port, en, 8, &got, 100, FALSE)); P_NUM("removed rest", got); got = 9; B("GetQueuedCompletionStatusEx empty", GetQueuedCompletionStatusEx(port, en, 8, &got, 20, FALSE)); B("GetQueuedCompletionStatusEx no room", GetQueuedCompletionStatusEx(port, en, 0, &got, 20, FALSE));
    B("not a port", GetQueuedCompletionStatus(ev, &n, &k, &po, 0)); B("post to an event", PostQueuedCompletionStatus(ev, 0, 0, NULL));
    B("SetFileCompletionNotificationModes", SetFileCompletionNotificationModes(h, FILE_SKIP_COMPLETION_PORT_ON_SUCCESS | FILE_SKIP_SET_EVENT_ON_HANDLE)); memset(&o, 0, sizeof o); SetLastError(0); r = ReadFile(h, b, 4, NULL, &o); if (r) take("skipped on success", port, 30, NULL); else { DWORD m; ULONG_PTR kk; OVERLAPPED *x; GetQueuedCompletionStatus(port, &m, &kk, &x, 1000); P_NUM("skipped on success", 0); P_STR("skipped on success packet", "ov null bytes 0 key 0"); }
    B("notification modes bad flag", SetFileCompletionNotificationModes(h, 0x80)); CloseHandle(h); HANDLE t = CreateThread(NULL, 0, close_late, port, 0, NULL); take("port closed while waiting", port, 2000, NULL); WaitForSingleObject(t, 2000); CloseHandle(t); CloseHandle(ev); leave();
}

static void t_scatter(void) {
    enter("vpf_sg"); char *m = (char *)VirtualAlloc(NULL, 8 * 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); __declspec(align(8)) FILE_SEGMENT_ELEMENT seg[4]; OVERLAPPED o; DWORD n = 0; HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL);
    HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING); for (int i = 0; i < 8; i++) memset(m + i * 4096, 'A' + i, 4096);
    #define SEG(...) do { int v_[] = { __VA_ARGS__ }; memset(seg, 0, sizeof seg); for (int i_ = 0; i_ < (int)(sizeof v_ / sizeof *v_); i_++) seg[i_].Buffer = PtrToPtr64((m + v_[i_] * 4096)); memset(&o, 0, sizeof o); o.hEvent = ev; } while (0)
    #define DONE(name, call) do { SetLastError(0); BOOL r_ = (call); DWORD e_ = GetLastError(); if (!r_ && e_ == ERROR_IO_PENDING) { r_ = GetOverlappedResult(h, &o, &n, TRUE); e_ = r_ ? 0 : GetLastError(); } else n = (DWORD)o.InternalHigh; printf("%s = %d bytes %lu | %lu\n", name, r_, r_ ? n : 0, r_ ? 0 : e_); } while (0)
    SEG(2, 0, 1); DONE("WriteFileGather", WriteFileGather(h, seg, 3 * 4096, NULL, &o)); SEG(5, 4, 3); DONE("ReadFileScatter", ReadFileScatter(h, seg, 3 * 4096, NULL, &o)); printf("pages : %c%c%c\n", m[5 * 4096], m[4 * 4096 + 4095], m[3 * 4096]);
    SEG(6); DONE("size not whole pages", ReadFileScatter(h, seg, 100, NULL, &o)); SEG(6); o.Offset = 3 * 4096; DONE("at the end", ReadFileScatter(h, seg, 4096, NULL, &o)); SEG(6); o.Offset = 5; DONE("odd offset", ReadFileScatter(h, seg, 4096, NULL, &o)); CloseHandle(h);
    h = op("f", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_OVERLAPPED); SEG(6); DONE("buffered handle", ReadFileScatter(h, seg, 4096, NULL, &o)); CloseHandle(h); h = op("f", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING); SEG(6); DONE("synchronous handle", ReadFileScatter(h, seg, 4096, NULL, &o)); CloseHandle(h);
    CloseHandle(ev); VirtualFree(m, 0, MEM_RELEASE); leave();
}

static void t_locks(void) {
    enter("vpf_lock"); put("f", "0123456789"); DWORD n; char b[16]; OVERLAPPED o; HANDLE a = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), c = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), v = op("f", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_OVERLAPPED);
    B("LockFile", LockFile(a, 2, 0, 3, 0)); B("same handle overlapping", LockFile(a, 3, 0, 1, 0)); n = 9; B("read locked bytes from another handle", ReadFile(c, b, 10, &n, NULL)); P_NUM("count", n); SetFilePointer(c, 0, NULL, FILE_BEGIN); B("read before the lock", ReadFile(c, b, 2, &n, NULL)); SetFilePointer(c, 4, NULL, FILE_BEGIN); B("write locked bytes from another handle", WriteFile(c, "x", 1, &n, NULL)); SetFilePointer(a, 0, NULL, FILE_BEGIN); B("owner reads", ReadFile(a, b, 10, &n, NULL));
    B("truncate through another handle", SetFilePointer(c, 3, NULL, FILE_BEGIN) == 3 && SetEndOfFile(c)); B("unlock part of a range", UnlockFile(a, 2, 0, 2, 0)); B("unlock from another handle", UnlockFile(c, 2, 0, 3, 0)); B("unlock", UnlockFile(a, 2, 0, 3, 0)); B("unlock twice", UnlockFile(a, 2, 0, 3, 0));
    B("lock beyond the end", LockFile(a, 1000, 5, 10, 0)); B("unlock beyond the end", UnlockFile(a, 1000, 5, 10, 0)); B("lock no bytes", LockFile(a, 5, 0, 0, 0)); B("unlock no bytes", UnlockFile(a, 5, 0, 0, 0));
    memset(&o, 0, sizeof o); B("shared lock", LockFileEx(a, LOCKFILE_FAIL_IMMEDIATELY, 0, 5, 0, &o)); B("shared lock by another", LockFileEx(c, LOCKFILE_FAIL_IMMEDIATELY, 0, 5, 0, &o)); SetFilePointer(c, 0, NULL, FILE_BEGIN); B("read under shared lock", ReadFile(c, b, 2, &n, NULL)); SetFilePointer(c, 0, NULL, FILE_BEGIN); B("write under shared lock", WriteFile(c, "x", 1, &n, NULL)); SetFilePointer(a, 0, NULL, FILE_BEGIN); B("shared owner writes", WriteFile(a, "x", 1, &n, NULL)); UnlockFileEx(a, 0, 5, 0, &o); UnlockFileEx(c, 0, 5, 0, &o);
    memset(&o, 0, sizeof o); LockFileEx(a, LOCKFILE_EXCLUSIVE_LOCK, 0, 4, 0, &o); OVERLAPPED w; memset(&w, 0, sizeof w); w.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); B("overlapped lock that must wait", LockFileEx(v, LOCKFILE_EXCLUSIVE_LOCK, 0, 4, 0, &w)); P_NUM("still waiting", WaitForSingleObject(w.hEvent, 30)); CloseHandle(a); P_NUM("granted when the owner closes", WaitForSingleObject(w.hEvent, 2000)); B("result", GetOverlappedResult(v, &w, &n, FALSE));
    CloseHandle(w.hEvent); CloseHandle(v); CloseHandle(c); leave();
}

PROBE_MAIN({ "overlapped", t_overlapped }, { "completion_routine", t_completion_routine }, { "iocp", t_iocp }, { "scatter", t_scatter }, { "locks", t_locks })
