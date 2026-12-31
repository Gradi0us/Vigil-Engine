// Xoá, xoá khi đóng, chờ xoá, chuyển, chép có báo tiến độ, thay tệp.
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

static int listed(const char *p) { WIN32_FIND_DATAA f; HANDLE h = FindFirstFileA(p, &f); if (!VALID(h)) return 0; FindClose(h); return 1; }

static void t_delete_open(void) { // DeleteFile khi còn người mở (có chia sẻ xoá)
    enter("vpf_del"); put("f", "data"); char b[8] = { 0 }; DWORD n = 0; HANDLE h = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0);
    B("delete an open file", DeleteFileA("f")); P_NUM("name exists", exists("f")); P_NUM("name listed", listed("f")); OPEN("open it again", op("f", GENERIC_READ, 7, OPEN_EXISTING, 0)); B("old handle still reads", ReadFile(h, b, 4, &n, NULL)); P_STR("data", b);
    FILE_STANDARD_INFO s; memset(&s, 0, sizeof s); GetFileInformationByHandleEx(h, FileStandardInfo, &s, sizeof s); printf("standard = pending %d links %lu\n", s.DeletePending, s.NumberOfLinks); OPEN("same name can be created", op("f", GENERIC_WRITE, 7, CREATE_NEW, 0)); B("delete again", DeleteFileA("f")); CloseHandle(h); P_NUM("exists at the end", exists("f"));
    put("r", "x"); SetFileAttributesA("r", FILE_ATTRIBUTE_READONLY); B("delete a readonly file", DeleteFileA("r")); SetFileAttributesA("r", FILE_ATTRIBUTE_NORMAL); B("delete missing", DeleteFileA("zz")); B("delete in missing directory", DeleteFileA("zz\\a")); B("delete wildcard", DeleteFileA("*")); B("delete empty name", DeleteFileA("")); CreateDirectoryA("d", NULL); B("delete a directory", DeleteFileA("d")); B("delete with separator", DeleteFileA("r\\"));
    HANDLE m = NULL; put("m", "mapped"); h = op("m", GENERIC_READ, 7, OPEN_EXISTING, 0); m = CreateFileMappingA(h, NULL, PAGE_READONLY, 0, 0, NULL); void *v = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0); CloseHandle(h); B("delete a mapped file", DeleteFileA("m")); P_NUM("mapped file exists", exists("m")); UnmapViewOfFile(v); CloseHandle(m); DeleteFileA("m"); P_NUM("gone after unmapping", exists("m")); leave();
}

static void t_delete_pending(void) {
    enter("vpf_pend"); put("f", "data"); HANDLE h = op("f", GENERIC_READ | DELETE, 7, OPEN_EXISTING, 0), g; FILE_DISPOSITION_INFO on = { TRUE }, off = { FALSE }; FILE_STANDARD_INFO s;
    B("mark", SetFileInformationByHandle(h, FileDispositionInfo, &on, sizeof on)); memset(&s, 0, sizeof s); GetFileInformationByHandleEx(h, FileStandardInfo, &s, sizeof s); P_NUM("pending flag", s.DeletePending); P_VAL("attributes of a pending file", GetFileAttributesA("f") != INVALID_FILE_ATTRIBUTES); OPEN("open pending", op("f", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("create over pending", op("f", GENERIC_WRITE, 7, CREATE_ALWAYS, 0)); OPEN("create_new over pending", op("f", GENERIC_WRITE, 7, CREATE_NEW, 0)); P_NUM("pending is listed", listed("f")); B("delete pending", DeleteFileA("f")); B("move pending", MoveFileA("f", "g"));
    B("unmark", SetFileInformationByHandle(h, FileDispositionInfo, &off, sizeof off)); OPEN("open after unmarking", op("f", GENERIC_READ, 7, OPEN_EXISTING, 0)); CloseHandle(h); P_NUM("kept", exists("f"));
    h = op("f", DELETE, 7, OPEN_EXISTING, 0); g = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0); SetFileInformationByHandle(h, FileDispositionInfo, &on, sizeof on); CloseHandle(h); OPEN("marking handle closed, another open", op("f", GENERIC_READ, 7, OPEN_EXISTING, 0)); CloseHandle(g); P_NUM("gone after the last handle", exists("f"));
    put("p", "x"); h = op("p", DELETE | GENERIC_READ, 7, OPEN_EXISTING, 0); g = op("p", GENERIC_READ, 7, OPEN_EXISTING, 0); DWORD px = 3; B("posix delete", SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)21, &px, sizeof px)); P_NUM("posix before close", exists("p")); CloseHandle(h); P_NUM("posix after close", exists("p")); OPEN("posix name is free", op("p", GENERIC_WRITE, 7, CREATE_NEW, 0)); CloseHandle(g);
    put("ro", "x"); SetFileAttributesA("ro", FILE_ATTRIBUTE_READONLY); h = op("ro", DELETE, 7, OPEN_EXISTING, 0); B("mark a readonly file", SetFileInformationByHandle(h, FileDispositionInfo, &on, sizeof on)); px = 0x13; B("mark readonly ignoring the attribute", SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)21, &px, sizeof px)); CloseHandle(h); P_NUM("readonly file exists", exists("ro"));
    CreateDirectoryA("d", NULL); put("d\\x", "1"); h = op("d", DELETE, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); B("mark a directory that is not empty", SetFileInformationByHandle(h, FileDispositionInfo, &on, sizeof on)); DeleteFileA("d\\x"); B("mark an empty directory", SetFileInformationByHandle(h, FileDispositionInfo, &on, sizeof on)); OPEN("create inside a pending directory", op("d\\y", GENERIC_WRITE, 7, CREATE_NEW, 0)); CloseHandle(h); P_NUM("directory gone", exists("d")); leave();
}

static void t_delete_on_close(void) {
    enter("vpf_doc"); HANDLE h = op("t", GENERIC_READ | GENERIC_WRITE, 7, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE), g; P_NUM("exists while open", exists("t")); OPEN("open sharing delete", op("t", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("open without sharing delete", op("t", GENERIC_READ, 3, OPEN_EXISTING, 0)); CloseHandle(h); P_NUM("gone", exists("t"));
    h = op("t", GENERIC_WRITE, 7, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE); g = op("t", GENERIC_READ, 7, OPEN_EXISTING, 0); CloseHandle(h); OPEN("first closed, second open", op("t", GENERIC_READ, 7, OPEN_EXISTING, 0)); P_NUM("exists while second is open", exists("t")); CloseHandle(g); P_NUM("gone after both", exists("t"));
    h = op("t", GENERIC_WRITE, 0, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE); FILE_DISPOSITION_INFO off = { FALSE }; B("cannot be cancelled by disposition", SetFileInformationByHandle(h, FileDispositionInfo, &off, sizeof off)); CloseHandle(h); P_NUM("exists after trying to cancel", exists("t")); DeleteFileA("t");
    put("r", "x"); SetFileAttributesA("r", FILE_ATTRIBUTE_READONLY); OPEN("delete on close for a readonly file", op("r", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE)); P_NUM("readonly left", exists("r")); put("s", "x"); h = op("s", GENERIC_READ, 3, OPEN_EXISTING, 0); OPEN("delete on close against share mode", op("s", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE)); CloseHandle(h);
    CreateDirectoryA("d", NULL); h = op("d", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_DELETE_ON_CLOSE); B("directory delete on close", VALID(h)); CloseHandle(h); P_NUM("directory left", exists("d")); h = op("dup", GENERIC_WRITE, 7, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE); DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &g, 0, FALSE, DUPLICATE_SAME_ACCESS); CloseHandle(h); P_NUM("duplicate keeps it", exists("dup")); CloseHandle(g); P_NUM("duplicate closed", exists("dup")); leave();
}

static void t_directories(void) {
    enter("vpf_dir"); CreateDirectoryA("d", NULL); B("create existing", CreateDirectoryA("d", NULL)); B("create existing with separator", CreateDirectoryA("d\\", NULL)); put("f", "x"); B("create over a file", CreateDirectoryA("f", NULL)); B("create under a file", CreateDirectoryA("f\\d", NULL)); B("create without parent", CreateDirectoryA("zz\\a", NULL)); B("create bad name", CreateDirectoryA("a?", NULL)); B("create empty name", CreateDirectoryA("", NULL)); B("create with separator", CreateDirectoryA("e\\", NULL)); B("create the drive root", CreateDirectoryA("C:\\", NULL)); B("create dot", CreateDirectoryA(".", NULL)); B("create with forward slash", CreateDirectoryA("d/sub", NULL));
    B("remove not empty", RemoveDirectoryA("d")); B("remove a file", RemoveDirectoryA("f")); B("remove missing", RemoveDirectoryA("zz")); B("remove missing parent", RemoveDirectoryA("zz\\a")); B("remove with separator", RemoveDirectoryA("e\\")); HANDLE h = op("d\\sub", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); B("remove an open directory", RemoveDirectoryA("d\\sub")); P_NUM("open directory exists", exists("d\\sub")); CloseHandle(h); P_NUM("exists after closing", exists("d\\sub")); CreateDirectoryA("d\\sub", NULL); h = op("d\\sub", GENERIC_READ, 3, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); B("remove a directory not shared for delete", RemoveDirectoryA("d\\sub")); CloseHandle(h);
    CreateDirectoryA("cur", NULL); SetCurrentDirectoryA("cur"); B("remove the current directory", RemoveDirectoryA("..\\cur")); B("rename the current directory", MoveFileA("..\\cur", "..\\cur2")); SetCurrentDirectoryA(".."); B("SetCurrentDirectory to a file", SetCurrentDirectoryA("f")); B("SetCurrentDirectory missing", SetCurrentDirectoryA("zz")); B("SetCurrentDirectory missing parent", SetCurrentDirectoryA("zz\\a")); B("SetCurrentDirectory empty", SetCurrentDirectoryA("")); B("SetCurrentDirectory dot", SetCurrentDirectoryA(".")); B("CreateDirectoryEx", CreateDirectoryExA("d", "dx", NULL)); B("CreateDirectoryEx template missing", CreateDirectoryExA("zz", "dy", NULL)); leave();
}

static void t_move(void) {
    enter("vpf_move"); put("a", "A"); put("b", "B"); CreateDirectoryA("d", NULL); CreateDirectoryA("e", NULL); put("d\\x", "X");
    B("onto existing", MoveFileA("a", "b")); B("replace existing", MoveFileExA("a", "b", MOVEFILE_REPLACE_EXISTING)); slurp("replaced", "b"); B("missing source", MoveFileA("zz", "y")); B("missing source and target directory", MoveFileA("zz", "yy\\y")); B("missing target directory", MoveFileA("b", "zz\\b")); B("onto itself", MoveFileA("b", "b")); B("empty target", MoveFileA("b", "")); B("null target without delay flag", MoveFileExA("b", NULL, 0)); B("bad target name", MoveFileA("b", "a*")); B("bad flags", MoveFileExA("b", "c", MOVEFILE_DELAY_UNTIL_REBOOT | MOVEFILE_COPY_ALLOWED));
    B("case only", MoveFileA("b", "Bb")); B("case only 2", MoveFileA("Bb", "BB")); WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA("bb", &fd); P_STR("case after", VALID(h) ? fd.cFileName : "none"); FindClose(h);
    B("directory onto existing directory", MoveFileExA("d", "e", MOVEFILE_REPLACE_EXISTING)); B("directory onto a file", MoveFileExA("d", "bb", MOVEFILE_REPLACE_EXISTING)); B("file onto a directory", MoveFileExA("bb", "d", MOVEFILE_REPLACE_EXISTING)); B("directory into itself", MoveFileA("d", "d\\in")); B("directory", MoveFileA("d", "e\\d")); slurp("moved tree", "e\\d\\x");
    h = op("e\\d\\x", GENERIC_READ, 7, OPEN_EXISTING, 0); B("directory with an open file inside", MoveFileA("e\\d", "d")); CloseHandle(h); MoveFileA("d", "e\\d");
    put("s", "S"); put("t", "T"); SetFileAttributesA("t", FILE_ATTRIBUTE_READONLY); B("replace a readonly target", MoveFileExA("s", "t", MOVEFILE_REPLACE_EXISTING)); SetFileAttributesA("t", FILE_ATTRIBUTE_NORMAL); SetFileAttributesA("s", FILE_ATTRIBUTE_READONLY); B("move a readonly source", MoveFileA("s", "s2")); MoveFileA("s2", "s"); SetFileAttributesA("s", FILE_ATTRIBUTE_NORMAL);
    h = op("t", GENERIC_READ, 3, OPEN_EXISTING, 0); B("replace an open target", MoveFileExA("s", "t", MOVEFILE_REPLACE_EXISTING)); CloseHandle(h); put("s", "S"); put("t", "T"); h = op("t", GENERIC_READ, 7, OPEN_EXISTING, 0); B("replace a target open with delete sharing", MoveFileExA("s", "t", MOVEFILE_REPLACE_EXISTING)); CloseHandle(h); put("s", "S"); h = op("s", GENERIC_READ, 3, OPEN_EXISTING, 0); B("move an open source", MoveFileA("s", "s3")); CloseHandle(h); h = op("s", GENERIC_READ, 7, OPEN_EXISTING, 0); B("move a source open with delete sharing", MoveFileA("s", "s3")); put("s3", "changed"); char b[16] = { 0 }; DWORD n; ReadFile(h, b, 15, &n, NULL); P_STR("handle follows the file", b); CloseHandle(h);
    B("MoveFile trailing dot", MoveFileA("s3", "s4.")); P_NUM("dot dropped", exists("s4")); leave();
}

static struct { int calls, starts, streams; LONGLONG total, last; int back, mono; DWORD first, stream; void *data; } pg;
static DWORD CALLBACK progress(LARGE_INTEGER total, LARGE_INTEGER done, LARGE_INTEGER ssize, LARGE_INTEGER sdone, DWORD stream, DWORD why, HANDLE a, HANDLE b, void *data) {
    (void)ssize; (void)sdone; if (!pg.calls++) { pg.first = why; pg.stream = stream; pg.starts = VALID(a) && VALID(b) && done.QuadPart == 0; } else pg.mono |= done.QuadPart < pg.last; if (why == CALLBACK_STREAM_SWITCH) pg.streams++; pg.total = total.QuadPart; pg.last = done.QuadPart; pg.data = data; return pg.back;
}
static void copy_with(const char *name, int back, DWORD flags) { memset(&pg, 0, sizeof pg); pg.back = back; DeleteFileA("out"); B(name, CopyFileExA("big", "out", progress, (void *)7, NULL, flags)); P_NUM(nm("%s target exists", name), exists("out")); P_NUM(nm("%s called", name), pg.calls > 1 ? 2 : pg.calls); }
static void t_copy(void) {
    enter("vpf_copy"); put("a", "A"); put("b", "B"); B("fail if exists", CopyFileA("a", "b", TRUE)); B("overwrite", CopyFileA("a", "b", FALSE)); slurp("overwritten", "b"); B("missing", CopyFileA("zz", "y", FALSE)); B("missing directory", CopyFileA("a", "zz\\y", FALSE)); B("onto itself", CopyFileA("a", "a", FALSE)); slurp("not damaged", "a"); CreateDirectoryA("d", NULL); B("a directory", CopyFileA("d", "e", FALSE)); B("onto a directory", CopyFileA("a", "d", FALSE));
    SetFileAttributesA("b", FILE_ATTRIBUTE_READONLY); B("over readonly", CopyFileA("a", "b", FALSE)); B("copy a readonly file", CopyFileA("b", "c", TRUE)); P_HR("copy is readonly", GetFileAttributesA("c")); SetFileAttributesA("b", 0); SetFileAttributesA("b", FILE_ATTRIBUTE_HIDDEN); B("over hidden", CopyFileA("a", "b", FALSE)); P_HR("attributes come from the source", GetFileAttributesA("b"));
    HANDLE h = op("a", GENERIC_READ, 0, OPEN_EXISTING, 0); B("source not shared", CopyFileA("a", "y", FALSE)); CloseHandle(h); h = op("a", GENERIC_WRITE, 7, OPEN_EXISTING, 0); B("source open for writing", CopyFileA("a", "y", FALSE)); CloseHandle(h); h = op("y", GENERIC_READ, 1, OPEN_EXISTING, 0); B("target open", CopyFileA("a", "y", FALSE)); CloseHandle(h);
    DWORD n; h = op("big", GENERIC_WRITE, 0, CREATE_ALWAYS, 0); static char z[65536]; for (int i = 0; i < 48; i++) WriteFile(h, z, sizeof z, &n, NULL); CloseHandle(h);
    copy_with("progress continue", PROGRESS_CONTINUE, 0); printf("progress = first %lu stream %lu start %d switches %d total %lld last %lld backwards %d data %d\n", pg.first, pg.stream, pg.starts, pg.streams, pg.total, pg.last, pg.mono, (int)(INT_PTR)pg.data); copy_with("progress cancel", PROGRESS_CANCEL, 0); copy_with("progress stop", PROGRESS_STOP, 0); copy_with("progress quiet", PROGRESS_QUIET, 0); copy_with("progress restartable", PROGRESS_CONTINUE, COPY_FILE_RESTARTABLE); copy_with("progress no buffering", PROGRESS_CONTINUE, COPY_FILE_NO_BUFFERING);
    BOOL stop = TRUE; DeleteFileA("out"); B("cancel flag set", CopyFileExA("big", "out", NULL, NULL, &stop, 0)); P_NUM("cancelled target", exists("out")); B("CopyFileEx fail if exists", CopyFileExA("a", "b", NULL, NULL, NULL, COPY_FILE_FAIL_IF_EXISTS)); memset(&pg, 0, sizeof pg); put("empty", ""); CopyFileExA("empty", "empty2", progress, NULL, NULL, 0); P_NUM("empty file progress calls", pg.calls); memset(&pg, 0, sizeof pg); B("MoveFileWithProgress on one volume", MoveFileWithProgressA("empty", "empty3", progress, NULL, MOVEFILE_COPY_ALLOWED)); P_NUM("move calls", pg.calls);
    P_HR("CopyFile2", CopyFile2(L"a", L"n2", NULL)); COPYFILE2_EXTENDED_PARAMETERS cp; memset(&cp, 0, sizeof cp); cp.dwSize = sizeof cp; cp.dwCopyFlags = COPY_FILE_FAIL_IF_EXISTS; P_HR("CopyFile2 exists", CopyFile2(L"a", L"n2", &cp)); P_HR("CopyFile2 missing", CopyFile2(L"zz", L"n3", NULL)); cp.dwSize = 3; P_HR("CopyFile2 bad size", CopyFile2(L"a", L"n4", &cp)); leave();
}

static void t_replace(void) {
    enter("vpf_repl"); put("cur", "old"); put("new", "new"); HANDLE h = op("cur", GENERIC_WRITE, 7, OPEN_EXISTING, 0); FILETIME c = { 0x12345678, 0x01C00000 }; SetFileTime(h, &c, NULL, NULL); CloseHandle(h); SetFileAttributesA("cur", FILE_ATTRIBUTE_HIDDEN);
    B("with backup", ReplaceFileA("cur", "new", "bak", 0, NULL, NULL)); slurp("current", "cur"); slurp("backup", "bak"); P_NUM("replacement is gone", !exists("new")); WIN32_FILE_ATTRIBUTE_DATA i; GetFileAttributesExA("cur", GetFileExInfoStandard, &i); B("creation time is kept", i.ftCreationTime.dwLowDateTime == c.dwLowDateTime && i.ftCreationTime.dwHighDateTime == c.dwHighDateTime); P_HR("attributes are kept", i.dwFileAttributes);
    put("new", "3"); B("existing backup is overwritten", ReplaceFileA("cur", "new", "bak", 0, NULL, NULL)); slurp("backup 2", "bak"); put("new", "4"); B("without backup", ReplaceFileA("cur", "new", NULL, 0, NULL, NULL)); slurp("current 2", "cur"); put("new", "5"); B("replaced is missing", ReplaceFileA("zz", "new", NULL, 0, NULL, NULL)); B("replacement is missing", ReplaceFileA("cur", "zz", NULL, 0, NULL, NULL)); slurp("current untouched", "cur"); SetFileAttributesA("cur", FILE_ATTRIBUTE_READONLY); B("replaced is readonly", ReplaceFileA("cur", "new", NULL, 0, NULL, NULL)); SetFileAttributesA("cur", FILE_ATTRIBUTE_NORMAL);
    put("new", "6"); h = op("cur", GENERIC_READ, 3, OPEN_EXISTING, 0); B("replaced is open", ReplaceFileA("cur", "new", NULL, 0, NULL, NULL)); CloseHandle(h); put("new", "6"); put("cur", "x"); h = op("cur", GENERIC_READ, 7, OPEN_EXISTING, 0); B("replaced is open with delete sharing", ReplaceFileA("cur", "new", "bak", 0, NULL, NULL)); CloseHandle(h); put("new", "6"); h = op("new", GENERIC_READ, 1, OPEN_EXISTING, 0); B("replacement is open", ReplaceFileA("cur", "new", NULL, 0, NULL, NULL)); CloseHandle(h); leave();
}

PROBE_MAIN({ "delete_open", t_delete_open }, { "delete_pending", t_delete_pending }, { "delete_on_close", t_delete_on_close }, { "directories", t_directories }, { "move", t_move }, { "copy", t_copy }, { "replace", t_replace })
