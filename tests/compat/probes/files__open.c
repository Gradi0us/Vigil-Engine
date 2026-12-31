// Mở tệp: cách tạo, quyền, chia sẻ (trong và ngoài tiến trình), con trỏ tệp, lỗi, thiết bị.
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
#include <winioctl.h>

static void t_dispositions(void) {
    enter("vpf_disp");
    for (int have = 0; have < 2; have++) for (DWORD d = 0; d <= 6; d++) {
        DeleteFileA("a"); if (have) put("a", "hello");
        OPEN(nm("disp %lu exists %d", d, have), op("a", GENERIC_READ | GENERIC_WRITE, 0, d, FILE_ATTRIBUTE_NORMAL));
        WIN32_FILE_ATTRIBUTE_DATA i; P_NUM(nm("disp %lu exists %d size", d, have), GetFileAttributesExA("a", GetFileExInfoStandard, &i) ? (int)i.nFileSizeLow : -1);
    }
    put("a", "hello"); OPEN("create_always read only access", op("a", GENERIC_READ, 0, CREATE_ALWAYS, 0)); slurp("content after", "a");
    put("a", "hello"); OPEN("truncate read only access", op("a", GENERIC_READ, 0, TRUNCATE_EXISTING, 0)); slurp("content after truncate", "a");
    OPEN("create_new no access", op("n", 0, 0, CREATE_NEW, 0)); B("created with no access", exists("n"));
    static const DWORD at[] = { FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_SYSTEM, FILE_ATTRIBUTE_READONLY };
    for (int i = 0; i < 3; i++) {
        put("h", "x"); SetFileAttributesA("h", at[i]);
        OPEN(nm("create_always over attr %lx plain", at[i]), op("h", GENERIC_WRITE, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL));
        OPEN(nm("create_always over attr %lx same", at[i]), op("h", GENERIC_WRITE, 0, CREATE_ALWAYS, at[i]));
        OPEN(nm("open_existing write attr %lx", at[i]), op("h", GENERIC_WRITE, 0, OPEN_EXISTING, 0));
        OPEN(nm("open_existing delete attr %lx", at[i]), op("h", DELETE, 0, OPEN_EXISTING, 0));
        OPEN(nm("open_existing maximum attr %lx", at[i]), op("h", MAXIMUM_ALLOWED, 0, OPEN_EXISTING, 0));
        SetFileAttributesA("h", FILE_ATTRIBUTE_NORMAL); DeleteFileA("h");
    }
    static const DWORD mk[] = { 0, FILE_ATTRIBUTE_NORMAL, FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_READONLY, FILE_ATTRIBUTE_TEMPORARY, FILE_ATTRIBUTE_SYSTEM, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_NORMAL, FILE_ATTRIBUTE_DIRECTORY };
    for (int i = 0; i < 8; i++) {
        HANDLE h = op("m", GENERIC_WRITE, 0, CREATE_NEW, mk[i]); if (VALID(h)) CloseHandle(h);
        P_HR(nm("attributes created with %lx", mk[i]), GetFileAttributesA("m")); SetFileAttributesA("m", FILE_ATTRIBUTE_NORMAL); DeleteFileA("m");
    }
    // tệp tạo với READONLY vẫn ghi được qua chính handle đó
    HANDLE h = op("ro", GENERIC_WRITE, 0, CREATE_NEW, FILE_ATTRIBUTE_READONLY); DWORD n = 0; B("write through handle of new readonly file", WriteFile(h, "abc", 3, &n, NULL)); P_NUM("written", n); CloseHandle(h);
    OPEN("reopen it for write", op("ro", GENERIC_WRITE, 0, OPEN_EXISTING, 0));
    typedef HANDLE (WINAPI *Create2)(LPCWSTR, DWORD, DWORD, DWORD, LPCREATEFILE2_EXTENDED_PARAMETERS);
    Create2 c2 = (Create2)(void *)GetProcAddress(GetModuleHandleA("kernel32"), "CreateFile2"); CREATEFILE2_EXTENDED_PARAMETERS e = { 0 };
    if (!c2) P_SKIP("CreateFile2"); else {
        e.dwSize = sizeof e; e.dwFileAttributes = FILE_ATTRIBUTE_HIDDEN;
        OPEN("CreateFile2 new", c2(L"two", GENERIC_WRITE, 0, CREATE_NEW, &e)); P_HR("CreateFile2 attributes", GetFileAttributesA("two"));
        OPEN("CreateFile2 null params", c2(L"two", GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, NULL)); OPEN("CreateFile2 missing", c2(L"three", GENERIC_READ, 0, OPEN_EXISTING, NULL));
        e.dwSize = 4; OPEN("CreateFile2 bad size", c2(L"two", GENERIC_READ, 0, OPEN_EXISTING, &e));
    }
    leave();
}

static void t_sharing(void) {
    static const struct { DWORD a; const char *n; } first[] = { { GENERIC_READ, "r" }, { GENERIC_WRITE, "w" }, { GENERIC_READ | GENERIC_WRITE, "rw" }, { DELETE, "d" }, { FILE_READ_ATTRIBUTES, "attr" }, { FILE_APPEND_DATA, "append" }, { GENERIC_EXECUTE, "x" } };
    static const struct { DWORD a, s; } second[] = { { GENERIC_READ, 7 }, { GENERIC_WRITE, 7 }, { DELETE, 7 }, { FILE_READ_ATTRIBUTES, 7 }, { GENERIC_READ, 1 }, { GENERIC_READ, 0 }, { FILE_READ_ATTRIBUTES, 0 }, { GENERIC_WRITE, 2 } };
    static const DWORD share[] = { 0, 1, 2, 3, 4, 5, 7 };
    enter("vpf_share"); put("s", "data");
    for (int i = 0; i < 7; i++) for (int k = 0; k < 7; k++) {
        char o[80] = ""; HANDLE a = op("s", first[i].a, share[k], OPEN_EXISTING, 0);
        for (int j = 0; j < 8; j++) { SetLastError(0); HANDLE b = op("s", second[j].a, second[j].s, OPEN_EXISTING, 0); sprintf(o + strlen(o), "%s%lu", j ? " " : "", VALID(b) ? 0 : GetLastError()); if (VALID(b)) CloseHandle(b); }
        P_STR(nm("first %s share %lu", first[i].n, share[k]), o); if (VALID(a)) CloseHandle(a);
    }
    HANDLE a = op("s", GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, 0);
    B("delete while shared for read", DeleteFileA("s")); B("move while shared for read", MoveFileA("s", "t")); B("copy while shared for read", CopyFileA("s", "c", TRUE)); B("attributes while shared for read", SetFileAttributesA("s", FILE_ATTRIBUTE_ARCHIVE));
    OPEN("create_always while shared for read", op("s", GENERIC_READ, 7, CREATE_ALWAYS, 0)); CloseHandle(a); slurp("untouched", "s");
    a = op("s", GENERIC_READ, 0, OPEN_EXISTING, 0); HANDLE d = NULL; DuplicateHandle(GetCurrentProcess(), a, GetCurrentProcess(), &d, 0, FALSE, DUPLICATE_SAME_ACCESS); CloseHandle(a);
    OPEN("duplicate still holds the share mode", op("s", GENERIC_READ, 7, OPEN_EXISTING, 0)); CloseHandle(d); OPEN("free after last handle", op("s", GENERIC_READ, 0, OPEN_EXISTING, 0));
    CreateDirectoryA("dir", NULL); a = op("dir", GENERIC_READ, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); OPEN("directory opened exclusively", op("dir", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS));
    OPEN("new file inside it", op("dir\\x", GENERIC_WRITE, 0, CREATE_NEW, 0)); CloseHandle(a);
    leave();
}

// Tiến trình con giữ tệp: trò chơi và trình cập nhật dựa vào ERROR_SHARING_VIOLATION giữa hai tiến trình
static int hold(char **v) {
    HANDLE f = op(v[2], strtoul(v[3], NULL, 10), strtoul(v[4], NULL, 10), OPEN_EXISTING, strtoul(v[5], NULL, 10)), ready = OpenEventA(EVENT_ALL_ACCESS, FALSE, "VigilProbeHold1"), done = OpenEventA(EVENT_ALL_ACCESS, FALSE, "VigilProbeHold2");
    if (ready) SetEvent(ready); if (done) WaitForSingleObject(done, 5000);
    if (VALID(f)) CloseHandle(f); return VALID(f) ? 0 : 1;
}
static void t_other_process(void) {
    static const struct { DWORD a, s, fl; const char *n; } k[] = { { GENERIC_READ, 0, 0, "read exclusive" }, { GENERIC_READ, 1, 0, "read shared read" }, { GENERIC_WRITE, 1, 0, "write shared read" }, { GENERIC_READ, 7, 0, "read shared all" }, { DELETE, 7, FILE_FLAG_DELETE_ON_CLOSE, "delete on close" } };
    char exe[MAX_PATH], line[600]; GetModuleFileNameA(NULL, exe, MAX_PATH); enter("vpf_proc");
    for (int i = 0; i < 5; i++) {
        put("s", "data"); HANDLE ready = CreateEventA(NULL, TRUE, FALSE, "VigilProbeHold1"), done = CreateEventA(NULL, TRUE, FALSE, "VigilProbeHold2"); STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi;
        ResetEvent(ready); ResetEvent(done); _snprintf(line, 599, "\"%s\" @hold s %lu %lu %lu", exe, k[i].a, k[i].s, k[i].fl); line[599] = 0;
        if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { P_SKIP(k[i].n); CloseHandle(ready); CloseHandle(done); continue; }
        P_NUM(nm("%s child ready", k[i].n), WaitForSingleObject(ready, 5000));
        OPEN(nm("%s then read", k[i].n), op("s", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN(nm("%s then write", k[i].n), op("s", GENERIC_WRITE, 7, OPEN_EXISTING, 0));
        OPEN(nm("%s then read without sharing", k[i].n), op("s", GENERIC_READ, 0, OPEN_EXISTING, 0));
        B(nm("%s then copy", k[i].n), CopyFileA("s", "c", FALSE)); B(nm("%s then move", k[i].n), MoveFileA("s", "m")); MoveFileA("m", "s"); B(nm("%s then delete", k[i].n), DeleteFileA("s"));
        SetEvent(done); WaitForSingleObject(pi.hProcess, 5000); DWORD code = 99; GetExitCodeProcess(pi.hProcess, &code); P_NUM(nm("%s child", k[i].n), code);
        B(nm("%s file left", k[i].n), exists("s")); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); CloseHandle(ready); CloseHandle(done);
    }
    leave();
}

static void t_errors(void) {
    enter("vpf_err"); put("f", "hello world"); CreateDirectoryA("d", NULL); char b[64]; DWORD n; HANDLE h;
    OPEN("empty name", op("", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("missing", op("zz", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("missing parent", op("zz\\a", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("missing parent create", op("zz\\a", GENERIC_WRITE, 7, CREATE_ALWAYS, 0));
    OPEN("file used as directory", op("f\\a", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("file with trailing separator", op("f\\", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("new file with trailing separator", op("g\\", GENERIC_WRITE, 7, CREATE_NEW, 0));
    static const char *const bad[] = { "a*b", "a?b", "a<b", "a>b", "a|b", "a\"b", "a\tb", "a\x01" "b", "a:b:c:d", "d\\a*", ":x" };
    for (int i = 0; i < 11; i++) OPEN(nm("bad name %d", i), op(bad[i], GENERIC_WRITE, 7, CREATE_ALWAYS, 0));
    OPEN("directory as file", op("d", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("directory as file with separator", op("d\\", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("directory create_always", op("d", GENERIC_WRITE, 7, CREATE_ALWAYS, 0)); OPEN("directory create_new", op("d", GENERIC_WRITE, 7, CREATE_NEW, 0));
    OPEN("directory backup read", op("d", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS)); OPEN("directory backup write", op("d", GENERIC_WRITE, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS)); OPEN("directory backup open_always", op("d", GENERIC_READ, 7, OPEN_ALWAYS, FILE_FLAG_BACKUP_SEMANTICS));
    OPEN("directory attributes only", op("d", FILE_READ_ATTRIBUTES, 7, OPEN_EXISTING, 0)); OPEN("bad share bits", op("f", GENERIC_READ, 8, OPEN_EXISTING, 0)); OPEN("file with backup flag", op("f", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS));
    OPEN("generic all", op("f", GENERIC_ALL, 7, OPEN_EXISTING, 0)); OPEN("template handle ignored", CreateFileA("f", GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, INVALID_HANDLE_VALUE));
    h = op("d", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); n = 9; B("ReadFile on a directory", ReadFile(h, b, 4, &n, NULL)); P_NUM("bytes", n); P_NUM("GetFileType of a directory", GetFileType(h)); P_VAL("GetFileSize of a directory is zero or more", GetFileSize(h, NULL) != INVALID_FILE_SIZE); CloseHandle(h);
    h = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0);
    B("WriteFile on read handle", WriteFile(h, "x", 1, &n, NULL)); B("SetEndOfFile on read handle", SetEndOfFile(h)); B("FlushFileBuffers on read handle", FlushFileBuffers(h)); n = 9; B("ReadFile zero bytes", ReadFile(h, b, 0, &n, NULL)); P_NUM("zero bytes count", n); n = 9; B("WriteFile zero bytes on read handle", WriteFile(h, b, 0, &n, NULL));
    n = 9; B("ReadFile bad buffer", ReadFile(h, (void *)(ULONG_PTR)16, 4, &n, NULL)); P_NUM("bad buffer count", n); P_NUM("position after bad buffer", SetFilePointer(h, 0, NULL, FILE_CURRENT));
    void *ro = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY); B("ReadFile read-only buffer", ReadFile(h, ro, 4, &n, NULL)); B("bad pointer leaves file readable", ReadFile(h, b, 4, &n, NULL)); CloseHandle(h);
    h = op("f", GENERIC_WRITE, 7, OPEN_EXISTING, 0); B("ReadFile on write handle", ReadFile(h, b, 1, &n, NULL)); B("WriteFile bad buffer", WriteFile(h, (void *)(ULONG_PTR)16, 4, &n, NULL)); B("WriteFile from read-only memory", WriteFile(h, ro, 1, &n, NULL)); CloseHandle(h); VirtualFree(ro, 0, MEM_RELEASE);
    HANDLE r = NULL, w = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0); B("DuplicateHandle read only", DuplicateHandle(GetCurrentProcess(), w, GetCurrentProcess(), &r, GENERIC_READ, FALSE, 0)); B("write through it", WriteFile(r, "x", 1, &n, NULL)); B("read through it", ReadFile(r, b, 1, &n, NULL)); P_NUM("position is shared", SetFilePointer(w, 0, NULL, FILE_CURRENT)); CloseHandle(r);
    HANDLE q = ReOpenFile(w, GENERIC_READ, 7, 0); B("ReOpenFile", VALID(q)); if (VALID(q)) { P_NUM("ReOpenFile has its own position", SetFilePointer(q, 0, NULL, FILE_CURRENT)); CloseHandle(q); } CloseHandle(w);
    w = op("f", GENERIC_READ, 1, OPEN_EXISTING, 0); B("ReOpenFile for write against share mode", VALID(ReOpenFile(w, GENERIC_WRITE, 7, 0))); CloseHandle(w);
    leave();
}

static void t_append(void) {
    enter("vpf_app"); put("f", "abc"); DWORD n; HANDLE h = op("f", FILE_APPEND_DATA | SYNCHRONIZE, 7, OPEN_EXISTING, 0); char b[16];
    SetFilePointer(h, 0, NULL, FILE_BEGIN); B("append write", WriteFile(h, "DE", 2, &n, NULL)); slurp("append ignores position", "f"); P_NUM("position after append", SetFilePointer(h, 0, NULL, FILE_CURRENT));
    B("append handle cannot truncate", SetEndOfFile(h)); B("append handle cannot read", ReadFile(h, b, 1, &n, NULL)); B("append handle flush", FlushFileBuffers(h)); CloseHandle(h);
    h = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0); OVERLAPPED o; memset(&o, 0, sizeof o); o.Offset = o.OffsetHigh = 0xFFFFFFFF; B("write at offset -1", WriteFile(h, "FG", 2, &n, &o)); slurp("offset -1 appends", "f");
    memset(&o, 0, sizeof o); o.Offset = 1; B("write with OVERLAPPED on synchronous handle", WriteFile(h, "ZZ", 2, &n, &o)); P_NUM("position follows OVERLAPPED", SetFilePointer(h, 0, NULL, FILE_CURRENT)); slurp("after", "f");
    memset(&o, 0, sizeof o); o.Offset = 100; n = 9; B("read past the end with OVERLAPPED", ReadFile(h, b, 4, &n, &o)); P_NUM("count", n); P_HR("Internal", o.Internal); SetFilePointer(h, 100, NULL, FILE_BEGIN); n = 9; B("read past the end", ReadFile(h, b, 4, &n, NULL)); P_NUM("count without OVERLAPPED", n); CloseHandle(h);
    h = op("f", FILE_APPEND_DATA | FILE_WRITE_DATA, 7, OPEN_EXISTING, 0); B("both rights write in place", WriteFile(h, "q", 1, &n, NULL)); CloseHandle(h); slurp("in place", "f");
    HANDLE a = op("f", FILE_APPEND_DATA, 7, OPEN_EXISTING, 0), c = op("f", FILE_APPEND_DATA, 7, OPEN_EXISTING, 0); WriteFile(a, "1", 1, &n, NULL); WriteFile(c, "2", 1, &n, NULL); WriteFile(a, "3", 1, &n, NULL); CloseHandle(a); CloseHandle(c); slurp("two appenders", "f");
    leave();
}

static void seek(HANDLE h, const char *name, LONG lo, LONG *hi, DWORD how) { LONG k = hi ? *hi : 0; SetLastError(P_UNSET); DWORD r = SetFilePointer(h, lo, hi ? &k : NULL, how), e = GetLastError(); printf("%s = %lu %ld | %ld\n", name, r, hi ? k : 0, e == P_UNSET ? -1L : (long)e); }
static void t_seek(void) {
    enter("vpf_seek"); put("f", "0123456789"); HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 0, OPEN_EXISTING, 0); LONG hi; LARGE_INTEGER d, p; DWORD n; char b[16] = { 0 };
    seek(h, "begin 4", 4, NULL, FILE_BEGIN); seek(h, "current -2", -2, NULL, FILE_CURRENT); seek(h, "end -3", -3, NULL, FILE_END); seek(h, "current -100", -100, NULL, FILE_CURRENT); seek(h, "position kept after a failure", 0, NULL, FILE_CURRENT); seek(h, "method 3", 0, NULL, 3); seek(h, "begin -1", -1, NULL, FILE_BEGIN);
    hi = 1; seek(h, "begin 4G+5", 5, &hi, FILE_BEGIN); seek(h, "current past 4G without high", 0, NULL, FILE_CURRENT); hi = 0; seek(h, "begin 0xffffffff", -1, &hi, FILE_BEGIN); hi = -1; seek(h, "end -4 with high", -4, &hi, FILE_END); hi = -1; seek(h, "begin negative with high", 0, &hi, FILE_BEGIN);
    d.QuadPart = -11; B("Ex end -11", SetFilePointerEx(h, d, &p, FILE_END)); d.QuadPart = 20; p.QuadPart = 0; B("Ex begin 20", SetFilePointerEx(h, d, &p, FILE_BEGIN)); P_NUM("Ex position", p.QuadPart); P_NUM("size not changed by seeking", GetFileSize(h, NULL));
    B("write past the end", WriteFile(h, "Z", 1, &n, NULL)); SetFilePointer(h, 8, NULL, FILE_BEGIN); ReadFile(h, b, 16, &n, NULL); P_HEX("gap is zero", b, n);
    SetFilePointer(h, 3, NULL, FILE_BEGIN); B("SetEndOfFile shrink", SetEndOfFile(h)); P_NUM("size", GetFileSize(h, NULL)); SetFilePointer(h, 6, NULL, FILE_BEGIN); B("SetEndOfFile grow", SetEndOfFile(h)); SetFilePointer(h, 0, NULL, FILE_BEGIN); memset(b, 1, 16); ReadFile(h, b, 16, &n, NULL); P_HEX("grown part is zero", b, n);
    FILE_ALLOCATION_INFO al; al.AllocationSize.QuadPart = 1 << 20; B("allocation larger", SetFileInformationByHandle(h, FileAllocationInfo, &al, sizeof al)); P_NUM("size after larger allocation", GetFileSize(h, NULL)); FILE_STANDARD_INFO st; GetFileInformationByHandleEx(h, FileStandardInfo, &st, sizeof st); B("allocation reported", st.AllocationSize.QuadPart >= 1 << 20);
    al.AllocationSize.QuadPart = 0; B("allocation zero", SetFileInformationByHandle(h, FileAllocationInfo, &al, sizeof al)); P_NUM("size after zero allocation", GetFileSize(h, NULL));
    FILE_END_OF_FILE_INFO ef; ef.EndOfFile.QuadPart = -1; B("end of file negative", SetFileInformationByHandle(h, FileEndOfFileInfo, &ef, sizeof ef)); ef.EndOfFile.QuadPart = 7; B("end of file 7", SetFileInformationByHandle(h, FileEndOfFileInfo, &ef, sizeof ef)); P_NUM("size 7", GetFileSize(h, NULL)); B("end of file short buffer", SetFileInformationByHandle(h, FileEndOfFileInfo, &ef, 4));
    B("FSCTL_SET_SPARSE", DeviceIoControl(h, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &n, NULL)); P_HR("sparse attribute", GetFileAttributesA("f") & FILE_ATTRIBUTE_SPARSE_FILE);
    d.QuadPart = 0x140000003; SetFilePointerEx(h, d, NULL, FILE_BEGIN); B("grow past 4 GB", SetEndOfFile(h)); DWORD up = 7; n = GetFileSize(h, &up); P_NUM("low", n); P_NUM("high", up); d.QuadPart = 0; GetFileSizeEx(h, &d); P_NUM("GetFileSizeEx", d.QuadPart);
    memset(b, 1, 16); OVERLAPPED o; memset(&o, 0, sizeof o); o.OffsetHigh = 1; o.Offset = 0x40000000; B("read past 4 GB", ReadFile(h, b, 16, &n, &o)); P_HEX("last bytes", b, n < 16 ? n : 16);
    up = 7; SetLastError(P_UNSET); n = GetCompressedFileSizeA("f", &up); B("sparse file takes little room", n < (1u << 20) && !up); CloseHandle(h);
    leave();
}

static void t_unbuffered(void) {
    enter("vpf_nobuf"); char *m = (char *)VirtualAlloc(NULL, 65536, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); DWORD n = 0; HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH);
    memset(m, 'a', 8192); B("aligned write", WriteFile(h, m, 8192, &n, NULL)); P_NUM("written", n); B("odd size write", WriteFile(h, m, 100, &n, NULL)); B("odd buffer write", WriteFile(h, m + 1, 4096, &n, NULL));
    P_VAL("odd seek", SetFilePointer(h, 100, NULL, FILE_BEGIN) == 100); B("read at an odd position", ReadFile(h, m, 4096, &n, NULL)); SetFilePointer(h, 0, NULL, FILE_BEGIN); B("aligned read", ReadFile(h, m + 8192, 4096, &n, NULL)); B("odd size read", ReadFile(h, m, 10, &n, NULL)); B("odd buffer read", ReadFile(h, m + 3, 4096, &n, NULL)); CloseHandle(h);
    put("s", "short tail"); h = op("s", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING); n = 0; B("read of a short file", ReadFile(h, m, 4096, &n, NULL)); P_NUM("short count", n); n = 9; B("second read", ReadFile(h, m, 4096, &n, NULL)); P_NUM("second count", n); CloseHandle(h);
    h = op("s", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING); FILE_STORAGE_INFO si; B("FileStorageInfo", GetFileInformationByHandleEx(h, FileStorageInfo, &si, sizeof si)); B("logical sector is 512 or 4096", si.LogicalBytesPerSector == 512 || si.LogicalBytesPerSector == 4096); CloseHandle(h);
    OPEN("append access with no buffering", op("s", FILE_APPEND_DATA, 7, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING)); OPEN("sequential hint", op("s", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN)); OPEN("random hint", op("s", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_RANDOM_ACCESS));
    VirtualFree(m, 0, MEM_RELEASE); leave();
}

static void t_devices(void) { // tên dành riêng: Windows 11 đã nới lỏng một phần
    static const char *const v[] = { "NUL", "nul", "NUL:", "NUL.txt", "NUL ", "NUL.", ".\\NUL", "sub\\NUL", "PRN", "CON.txt", "COM9", "COM9.txt", "LPT9", "LPT9.dat", "COM0", "nulx", "CONIN$.txt", "\\\\.\\NUL", "\\\\?\\NUL", "\\\\.\\khong_co", "\\\\.\\GLOBALROOT\\Device\\Null" };
    enter("vpf_dev"); CreateDirectoryA("sub", NULL);
    for (int i = 0; i < 21; i++) {
        SetLastError(P_UNSET); HANDLE h = op(v[i], GENERIC_WRITE, 7, OPEN_ALWAYS, 0); DWORD e = GetLastError(); int ty = VALID(h) ? (int)GetFileType(h) : -1; if (VALID(h)) CloseHandle(h);
        printf("device %s = %d type %d | %lu\n", v[i], VALID(h), ty, e == P_UNSET ? 0 : e);
    }
    HANDLE h = op("NUL", GENERIC_READ | GENERIC_WRITE, 0, OPEN_EXISTING, 0), g; DWORD n = 9; char b[8]; LARGE_INTEGER l; B("NUL write", WriteFile(h, "abc", 3, &n, NULL)); P_NUM("NUL written", n); B("NUL read", ReadFile(h, b, 8, &n, NULL)); P_NUM("NUL count", n);
    B("NUL GetFileSizeEx", GetFileSizeEx(h, &l)); P_VAL("NUL SetFilePointer", SetFilePointer(h, 0, NULL, FILE_END)); B("NUL FlushFileBuffers", FlushFileBuffers(h)); DWORD m; B("NUL GetConsoleMode", GetConsoleMode(h, &m)); BY_HANDLE_FILE_INFORMATION bi; B("NUL GetFileInformationByHandle", GetFileInformationByHandle(h, &bi)); B("NUL mapping", CreateFileMappingA(h, NULL, PAGE_READONLY, 0, 0, NULL));
    OPEN("NUL again while exclusive", g = op("NUL", GENERIC_READ, 0, OPEN_EXISTING, 0)); (void)g; CloseHandle(h);
    P_VAL("GetFileAttributes NUL", (int)GetFileAttributesA("NUL")); B("DeleteFile NUL", DeleteFileA("NUL")); B("CreateDirectory NUL", CreateDirectoryA("NUL", NULL)); B("CreateDirectory aux", CreateDirectoryA("aux", NULL)); B("CopyFile to NUL", CopyFileA("nulx", "NUL", FALSE));
    leave();
}

int main(int argc, char **argv) {
    static const P_Section s[] = { { "dispositions", t_dispositions }, { "sharing", t_sharing }, { "other_process", t_other_process }, { "errors", t_errors }, { "append", t_append }, { "seek", t_seek }, { "unbuffered", t_unbuffered }, { "devices", t_devices } };
    if (argc > 5 && !strcmp(argv[1], "@hold")) return hold(argv);
    return probe_main(argc, argv, s, (int)(sizeof s / sizeof *s));
}
