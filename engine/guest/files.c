// Kiểm tra API tệp của Windows. Mỗi dòng một phép thử; mã thoát là số phép hỏng.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int total, bad;
static void check(int ok, const char *name, int line) {
    DWORD e = GetLastError(); total++;
    if (ok) printf("ok  %s\n", name); else { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); }
}
#define T(name, cond) check(!!(cond), name, __LINE__)
#define FAILS(name, call, err) do { SetLastError(0xdead); int r_ = !!(call); check(!r_ && GetLastError() == (err), name, __LINE__); } while (0)
#define INVALID(h) ((h) != INVALID_HANDLE_VALUE)

static HANDLE mk(const char *p, DWORD access, DWORD share, DWORD disp, DWORD fl) { return CreateFileA(p, access, share, NULL, disp, fl, NULL); }
static void put(const char *p, const char *s) { DWORD n; HANDLE h = mk(p, GENERIC_WRITE, 0, CREATE_ALWAYS, 0); WriteFile(h, s, (DWORD)strlen(s), &n, NULL); CloseHandle(h); }

static void basic(void) {
    HANDLE h; DWORD n, hi; char b[64]; LARGE_INTEGER li;
    FAILS("mở tệp không có", INVALID(mk("a.txt", GENERIC_READ, 0, OPEN_EXISTING, 0)), ERROR_FILE_NOT_FOUND);
    FAILS("mở trong thư mục không có", INVALID(mk("khong\\a.txt", GENERIC_READ, 0, OPEN_EXISTING, 0)), ERROR_PATH_NOT_FOUND);
    FAILS("tạo trong thư mục không có", INVALID(mk("khong\\a.txt", GENERIC_WRITE, 0, CREATE_ALWAYS, 0)), ERROR_PATH_NOT_FOUND);
    FAILS("tên có ký tự cấm", INVALID(mk("a?b", GENERIC_WRITE, 0, CREATE_ALWAYS, 0)), ERROR_INVALID_NAME);
    h = mk("a.txt", GENERIC_READ | GENERIC_WRITE, 0, CREATE_NEW, 0);
    T("CREATE_NEW", h != INVALID_HANDLE_VALUE);
    T("GetFileType là đĩa", GetFileType(h) == FILE_TYPE_DISK);
    T("WriteFile", WriteFile(h, "hello world", 11, &n, NULL) && n == 11);
    T("GetFileSize", GetFileSize(h, &hi) == 11 && hi == 0);
    T("GetFileSizeEx", GetFileSizeEx(h, &li) && li.QuadPart == 11);
    T("SetFilePointer đầu tệp", SetFilePointer(h, 6, NULL, FILE_BEGIN) == 6);
    T("ReadFile", ReadFile(h, b, 64, &n, NULL) && n == 5 && !memcmp(b, "world", 5));
    T("ReadFile ở cuối tệp", ReadFile(h, b, 64, &n, NULL) && n == 0);
    T("SetFilePointer lùi từ cuối", SetFilePointer(h, -5, NULL, FILE_END) == 6);
    FAILS("SetFilePointer trước đầu tệp", SetFilePointer(h, -50, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER, ERROR_NEGATIVE_SEEK);
    li.QuadPart = 5; T("SetFilePointerEx", SetFilePointerEx(h, li, &li, FILE_BEGIN) && li.QuadPart == 5);
    T("SetEndOfFile cắt ngắn", SetEndOfFile(h) && GetFileSize(h, NULL) == 5);
    OVERLAPPED o; memset(&o, 0, sizeof o); o.Offset = 1;
    T("ReadFile theo OVERLAPPED", ReadFile(h, b, 3, &n, &o) && n == 3 && !memcmp(b, "ell", 3));
    o.Offset = 100; FAILS("đọc OVERLAPPED quá cuối tệp", ReadFile(h, b, 3, &n, &o), ERROR_HANDLE_EOF);
    T("FlushFileBuffers", FlushFileBuffers(h));
    FAILS("mở khi không chia sẻ", INVALID(mk("a.txt", GENERIC_READ, 7, OPEN_EXISTING, 0)), ERROR_SHARING_VIOLATION);
    FAILS("xóa khi đang mở", DeleteFileA("a.txt"), ERROR_SHARING_VIOLATION);
    T("CloseHandle", CloseHandle(h));
    FAILS("CloseHandle lần hai", ReadFile(h, b, 1, &n, NULL), ERROR_INVALID_HANDLE);
    FAILS("CREATE_NEW khi đã có", INVALID(mk("a.txt", GENERIC_WRITE, 0, CREATE_NEW, 0)), ERROR_FILE_EXISTS);
    SetLastError(0); h = mk("a.txt", GENERIC_WRITE, 0, CREATE_ALWAYS, 0);
    T("CREATE_ALWAYS khi đã có", h != INVALID_HANDLE_VALUE && GetLastError() == ERROR_ALREADY_EXISTS && GetFileSize(h, NULL) == 0);
    FAILS("ReadFile trên handle chỉ ghi", ReadFile(h, b, 1, &n, NULL), ERROR_ACCESS_DENIED); CloseHandle(h);
    h = mk("A.TXT", GENERIC_READ, 7, OPEN_ALWAYS, 0);
    T("tên không phân biệt hoa thường", h != INVALID_HANDLE_VALUE && GetLastError() == ERROR_ALREADY_EXISTS);
    FAILS("WriteFile trên handle chỉ đọc", WriteFile(h, b, 1, &n, NULL), ERROR_ACCESS_DENIED); CloseHandle(h);
    SetLastError(5); h = mk("moi.txt", GENERIC_WRITE, 0, OPEN_ALWAYS, 0); T("OPEN_ALWAYS tệp mới", h != INVALID_HANDLE_VALUE && GetLastError() == 0); CloseHandle(h);
    h = mk("noi.txt", FILE_APPEND_DATA, 0, CREATE_ALWAYS, 0); WriteFile(h, "ab", 2, &n, NULL); SetFilePointer(h, 0, NULL, FILE_BEGIN); WriteFile(h, "cd", 2, &n, NULL);
    T("FILE_APPEND_DATA luôn ghi vào cuối", GetFileSize(h, NULL) == 4); CloseHandle(h);
    h = mk("tam.txt", GENERIC_WRITE | DELETE, 7, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE); CloseHandle(h);
    T("FILE_FLAG_DELETE_ON_CLOSE", GetFileAttributesA("tam.txt") == INVALID_FILE_ATTRIBUTES);
    h = mk("NUL", GENERIC_READ | GENERIC_WRITE, 3, OPEN_EXISTING, 0);
    T("tệp NUL", h != INVALID_HANDLE_VALUE && WriteFile(h, "x", 1, &n, NULL) && n == 1 && ReadFile(h, b, 1, &n, NULL) && n == 0 && GetFileType(h) == FILE_TYPE_CHAR); CloseHandle(h);
}

static void names(void) {
    wchar_t w[300], *part; char a[300]; DWORD n; HANDLE h;
    h = CreateFileW(L"tiếng Việt.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); T("tên tiếng Việt", h != INVALID_HANDLE_VALUE); CloseHandle(h);
    T("tên tiếng Việt viết hoa", GetFileAttributesW(L"TIẾNG VIỆT.TXT") != INVALID_FILE_ATTRIBUTES);
    T("GetFullPathNameW", GetFullPathNameW(L"C:\\a\\.\\b\\..\\c.txt", 300, w, &part) == 10 && !lstrcmpW(w, L"C:\\a\\c.txt") && part == w + 5);
    T("GetFullPathName đổi / thành \\", GetFullPathNameA("C:/x//y/", 300, a, NULL) == 7 && !strcmp(a, "C:\\x\\y\\"));
    T("GetFullPathName báo cỡ cần", GetFullPathNameA("C:\\abc", 3, a, NULL) == 7);
    n = GetCurrentDirectoryW(300, w); T("GetCurrentDirectoryW", n && w[1] == ':' && w[n] == 0);
    T("GetCurrentDirectory hỏi cỡ", GetCurrentDirectoryW(0, NULL) == n + 1);
    lstrcatW(w, L"\\a.txt"); T("đường dẫn tuyệt đối", GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES);
    wchar_t raw[320] = L"\\\\?\\"; lstrcatW(raw, w); T("tiền tố \\\\?\\", GetFileAttributesW(raw) != INVALID_FILE_ATTRIBUTES);
    T("GetTempPathW", (n = GetTempPathW(300, w)) > 0 && w[n - 1] == '\\');
    UINT u = GetTempFileNameA(".", "abc", 0, a); T("GetTempFileNameA tạo tệp", u && GetFileAttributesA(a) != INVALID_FILE_ATTRIBUTES); DeleteFileA(a);
    T("GetWindowsDirectoryA", GetWindowsDirectoryA(a, 300) > 0 && GetFileAttributesA(a) & FILE_ATTRIBUTE_DIRECTORY);
    T("GetDriveType ổ C", GetDriveTypeA("C:\\") == DRIVE_FIXED); T("GetLogicalDrives có C", GetLogicalDrives() & 4);
    ULARGE_INTEGER f, t; T("GetDiskFreeSpaceExA", GetDiskFreeSpaceExA("C:\\", &f, &t, NULL) && t.QuadPart >= f.QuadPart && t.QuadPart);
    T("GetVolumeInformationA", GetVolumeInformationA("C:\\", NULL, 0, &n, NULL, NULL, a, 300) && a[0]);
    h = mk("a.txt", GENERIC_READ, 7, OPEN_EXISTING, 0); n = GetFinalPathNameByHandleW(h, w, 300, 0);
    T("GetFinalPathNameByHandleW", n > 10 && !memcmp(w, L"\\\\?\\", 8) && !lstrcmpiW(w + n - 5, L"a.txt")); CloseHandle(h);
}

static void dirs(void) {
    WIN32_FIND_DATAW d; WIN32_FIND_DATAA da; HANDLE h; int n = 0, dots = 0, sub = 0;
    T("CreateDirectory", CreateDirectoryA("d1", NULL)); FAILS("CreateDirectory đã có", CreateDirectoryA("d1", NULL), ERROR_ALREADY_EXISTS);
    FAILS("CreateDirectory thiếu cha", CreateDirectoryA("khong\\d", NULL), ERROR_PATH_NOT_FOUND);
    T("thuộc tính thư mục", GetFileAttributesA("d1") & FILE_ATTRIBUTE_DIRECTORY);
    FAILS("mở thư mục như tệp", INVALID(mk("d1", GENERIC_READ, 7, OPEN_EXISTING, 0)), ERROR_ACCESS_DENIED);
    h = mk("d1", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); T("mở thư mục với BACKUP_SEMANTICS", h != INVALID_HANDLE_VALUE); CloseHandle(h);
    put("d1\\Mot.TXT", "1"); put("d1\\hai.txt", "22"); put("d1\\ba.dat", "333"); CreateDirectoryA("d1\\trong", NULL);
    h = FindFirstFileW(L"d1\\*", &d); T("FindFirstFileW", h != INVALID_HANDLE_VALUE);
    do { n++; if (d.cFileName[0] == '.') dots++; if (!lstrcmpiW(d.cFileName, L"trong")) sub = !!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY); if (!lstrcmpW(d.cFileName, L"ba.dat")) T("cỡ tệp khi liệt kê", d.nFileSizeLow == 3 && d.nFileSizeHigh == 0); } while (FindNextFileW(h, &d));
    T("FindNextFile hết", GetLastError() == ERROR_NO_MORE_FILES); T("đủ 6 mục, có . và ..", n == 6 && dots == 2 && sub); T("FindClose", FindClose(h));
    for (n = 0, h = FindFirstFileA("d1\\*.txt", &da); h != INVALID_HANDLE_VALUE;) { n++; if (!FindNextFileA(h, &da)) { FindClose(h); break; } } T("mẫu *.txt", n == 2);
    h = FindFirstFileA("d1\\H?I.*", &da); T("mẫu H?I.*", h != INVALID_HANDLE_VALUE && !strcmp(da.cFileName, "hai.txt")); FindClose(h);
    h = FindFirstFileA("d1\\mot.txt", &da); T("tìm đúng một tên, trả tên thật", h != INVALID_HANDLE_VALUE && !strcmp(da.cFileName, "Mot.TXT")); FindClose(h);
    FAILS("tìm không có", INVALID(FindFirstFileA("d1\\*.zip", &da)), ERROR_FILE_NOT_FOUND); FAILS("tìm trong thư mục không có", INVALID(FindFirstFileA("khong\\*", &da)), ERROR_PATH_NOT_FOUND);
    FAILS("RemoveDirectory còn tệp", RemoveDirectoryA("d1"), ERROR_DIR_NOT_EMPTY); FAILS("DeleteFile trên thư mục", DeleteFileA("d1"), ERROR_ACCESS_DENIED);
    T("SetCurrentDirectory", SetCurrentDirectoryA("d1") && GetFileAttributesA("hai.txt") != INVALID_FILE_ATTRIBUTES && GetFileAttributesA("..\\a.txt") != INVALID_FILE_ATTRIBUTES); SetCurrentDirectoryA("..");
    FAILS("SetCurrentDirectory không có", SetCurrentDirectoryA("khong"), ERROR_FILE_NOT_FOUND);
    T("CopyFile", CopyFileA("d1\\hai.txt", "d1\\chep.txt", TRUE)); FAILS("CopyFile không ghi đè", CopyFileA("d1\\hai.txt", "d1\\chep.txt", TRUE), ERROR_FILE_EXISTS);
    T("MoveFile", MoveFileA("d1\\chep.txt", "d1\\doi.txt") && GetFileAttributesA("d1\\chep.txt") == INVALID_FILE_ATTRIBUTES);
    FAILS("MoveFile đích đã có", MoveFileA("d1\\doi.txt", "d1\\hai.txt"), ERROR_ALREADY_EXISTS); T("MoveFileEx ghi đè", MoveFileExA("d1\\doi.txt", "d1\\hai.txt", MOVEFILE_REPLACE_EXISTING));
    FAILS("MoveFile nguồn không có", MoveFileA("d1\\khong", "d1\\x"), ERROR_FILE_NOT_FOUND);
    T("đặt READONLY", SetFileAttributesA("d1\\ba.dat", FILE_ATTRIBUTE_READONLY) && GetFileAttributesA("d1\\ba.dat") & FILE_ATTRIBUTE_READONLY);
    FAILS("ghi tệp READONLY", INVALID(mk("d1\\ba.dat", GENERIC_WRITE, 0, OPEN_EXISTING, 0)), ERROR_ACCESS_DENIED); FAILS("xóa tệp READONLY", DeleteFileA("d1\\ba.dat"), ERROR_ACCESS_DENIED);
    SetFileAttributesA("d1\\ba.dat", FILE_ATTRIBUTE_NORMAL);
    T("dọn d1", DeleteFileA("d1\\ba.dat") && DeleteFileA("d1\\hai.txt") && DeleteFileA("d1\\MOT.txt") && RemoveDirectoryA("d1\\trong") && RemoveDirectoryA("d1"));
    FAILS("RemoveDirectory không có", RemoveDirectoryA("d1"), ERROR_FILE_NOT_FOUND); FAILS("DeleteFile không có", DeleteFileA("d1"), ERROR_FILE_NOT_FOUND);
}

static void info(void) {
    HANDLE h = mk("t.bin", GENERIC_READ | GENERIC_WRITE | DELETE, 7, CREATE_ALWAYS, 0); FILETIME w = { 0x12345680, 0x01D00000 }, r; DWORD n; WriteFile(h, "12345", 5, &n, NULL);
    T("SetFileTime rồi GetFileTime", SetFileTime(h, NULL, NULL, &w) && GetFileTime(h, NULL, NULL, &r) && CompareFileTime(&w, &r) == 0);
    BY_HANDLE_FILE_INFORMATION i; T("GetFileInformationByHandle", GetFileInformationByHandle(h, &i) && i.nFileSizeLow == 5 && i.nNumberOfLinks == 1 && !(i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !CompareFileTime(&i.ftLastWriteTime, &w));
    FILE_STANDARD_INFO s; T("FileStandardInfo", GetFileInformationByHandleEx(h, FileStandardInfo, &s, sizeof s) && s.EndOfFile.QuadPart == 5 && !s.Directory && !s.DeletePending);
    FILE_BASIC_INFO b; T("FileBasicInfo", GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof b) && b.LastWriteTime.LowPart == w.dwLowDateTime);
    FILE_END_OF_FILE_INFO e; e.EndOfFile.QuadPart = 100; T("FileEndOfFileInfo", SetFileInformationByHandle(h, FileEndOfFileInfo, &e, sizeof e) && GetFileSize(h, NULL) == 100);
    WIN32_FILE_ATTRIBUTE_DATA a; T("GetFileAttributesEx", GetFileAttributesExA("t.bin", GetFileExInfoStandard, &a) && a.nFileSizeLow == 100);
    FILE_DISPOSITION_INFO d = { TRUE }; T("FileDispositionInfo", SetFileInformationByHandle(h, FileDispositionInfo, &d, sizeof d)); CloseHandle(h);
    T("tệp mất sau khi đóng", GetFileAttributesA("t.bin") == INVALID_FILE_ATTRIBUTES);
}

static void locks(void) {
    put("k.bin", "0123456789"); OVERLAPPED o; DWORD n; char c; memset(&o, 0, sizeof o);
    HANDLE a = mk("k.bin", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), b = mk("k.bin", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0);
    T("LockFile", LockFile(a, 2, 0, 3, 0)); FAILS("LockFile trùng vùng từ handle khác", LockFile(b, 4, 0, 5, 0), ERROR_LOCK_VIOLATION); T("LockFile vùng khác", LockFile(b, 6, 0, 2, 0));
    T("UnlockFile", UnlockFile(a, 2, 0, 3, 0) && UnlockFile(b, 6, 0, 2, 0)); FAILS("UnlockFile vùng chưa khóa", UnlockFile(a, 2, 0, 3, 0), ERROR_NOT_LOCKED);
    T("khóa chung hai handle", LockFileEx(a, LOCKFILE_FAIL_IMMEDIATELY, 0, 4, 0, &o) && LockFileEx(b, LOCKFILE_FAIL_IMMEDIATELY, 0, 4, 0, &o));
    FAILS("khóa riêng khi đang khóa chung", LockFileEx(a, LOCKFILE_FAIL_IMMEDIATELY | LOCKFILE_EXCLUSIVE_LOCK, 0, 4, 0, &o), ERROR_LOCK_VIOLATION);
    T("UnlockFileEx", UnlockFileEx(a, 0, 4, 0, &o) && UnlockFileEx(b, 0, 4, 0, &o));
    HANDLE d; T("DuplicateHandle chung vị trí đọc", DuplicateHandle(GetCurrentProcess(), a, GetCurrentProcess(), &d, 0, FALSE, DUPLICATE_SAME_ACCESS) && SetFilePointer(a, 7, NULL, FILE_BEGIN) == 7 && ReadFile(d, &c, 1, &n, NULL) && c == '7');
    CloseHandle(a); T("bản sao còn dùng được", ReadFile(d, &c, 1, &n, NULL) && c == '8'); CloseHandle(d); CloseHandle(b);
}

static void maps(void) {
    HANDLE f = mk("k.bin", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), m = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, NULL), g; char *p, *q, b[16]; DWORD n; MEMORY_BASIC_INFORMATION i;
    p = MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0); T("MapViewOfFile", p && !memcmp(p, "0123456789", 10) && p[10] == 0); p[0] = 'X'; T("FlushViewOfFile", FlushViewOfFile(p, 0));
    T("ghi qua ánh xạ thấy ở ReadFile", ReadFile(f, b, 10, &n, NULL) && b[0] == 'X'); T("VirtualQuery vùng ánh xạ", VirtualQuery(p, &i, sizeof i) == sizeof i && i.Type == MEM_MAPPED && i.State == MEM_COMMIT && i.Protect == PAGE_READWRITE);
    q = MapViewOfFile(m, FILE_MAP_COPY, 0, 0, 0); q[1] = 'Y'; T("FILE_MAP_COPY là bản riêng", p[1] == '1'); T("UnmapViewOfFile", UnmapViewOfFile(p) && UnmapViewOfFile(q)); CloseHandle(m); CloseHandle(f);
    put("rong.bin", ""); f = mk("rong.bin", GENERIC_READ, 7, OPEN_EXISTING, 0); FAILS("ánh xạ tệp rỗng", CreateFileMappingA(f, NULL, PAGE_READONLY, 0, 0, NULL), ERROR_FILE_INVALID); CloseHandle(f);
    SetLastError(5); m = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 200000, L"Local\\vigil-thu"); T("ánh xạ không có tệp", m && GetLastError() == 0);
    g = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 200000, L"Local\\vigil-thu"); T("mở lại theo tên", g && GetLastError() == ERROR_ALREADY_EXISTS);
    p = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0); q = MapViewOfFile(g, FILE_MAP_READ, 0, 65536, 100); p[65536 + 5] = 42; T("hai khung nhìn chung bộ nhớ", q && q[5] == 42);
    FAILS("độ lệch không chẵn 64 KB", MapViewOfFile(m, FILE_MAP_READ, 0, 4096, 0), ERROR_MAPPED_ALIGNMENT); UnmapViewOfFile(p); UnmapViewOfFile(q); CloseHandle(m); CloseHandle(g);
    FAILS("OpenFileMapping sau khi đóng hết", OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\vigil-thu"), ERROR_FILE_NOT_FOUND);
}

static void misc(void) {
    HANDLE r, w; char b[64]; DWORD n; T("CreatePipe", CreatePipe(&r, &w, NULL, 0)); T("ống", WriteFile(w, "abc", 3, &n, NULL) && PeekNamedPipe(r, NULL, 0, NULL, &n, NULL) && n == 3 && ReadFile(r, b, 64, &n, NULL) && n == 3 && GetFileType(r) == FILE_TYPE_PIPE);
    CloseHandle(w); FAILS("đọc ống đã đóng", ReadFile(r, b, 64, &n, NULL), ERROR_BROKEN_PIPE); CloseHandle(r);
    char ini[300]; GetFullPathNameA("cau hinh.ini", 300, ini, NULL); T("WritePrivateProfileString", WritePrivateProfileStringA("Video", "Width", "1280", ini) && WritePrivateProfileStringA("Audio", "Volume", "7", ini) && WritePrivateProfileStringA("video", "Height", "720", ini) && WritePrivateProfileStringA("Video", "width", "1920", ini));
    T("GetPrivateProfileInt", GetPrivateProfileIntA("VIDEO", "WIDTH", 0, ini) == 1920 && GetPrivateProfileIntA("Video", "Height", 0, ini) == 720 && GetPrivateProfileIntA("Video", "x", 9, ini) == 9);
    T("GetPrivateProfileString", GetPrivateProfileStringA("Audio", "Volume", "?", b, 64, ini) == 1 && b[0] == '7' && GetPrivateProfileStringA("a", "b", "mac dinh", b, 64, ini) == 8 && !strcmp(b, "mac dinh"));
    T("tên các mục INI", GetPrivateProfileSectionNamesA(b, 64, ini) == 12 && !memcmp(b, "Video\0Audio\0", 13));
}

static void async(void) {
    HANDLE h = mk("k.bin", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, FILE_FLAG_OVERLAPPED), io; OVERLAPPED o, *po = NULL; char b[8] = { 0 }; DWORD n = 0; ULONG_PTR key = 0; memset(&o, 0, sizeof o);
    o.Offset = 4; o.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); BOOL r = ReadFile(h, b, 3, NULL, &o);
    T("ReadFile bất đồng bộ", (r || GetLastError() == ERROR_IO_PENDING) && GetOverlappedResult(h, &o, &n, TRUE) && n == 3 && !memcmp(b, "456", 3)); T("sự kiện của OVERLAPPED được đặt", WaitForSingleObject(o.hEvent, 1000) == WAIT_OBJECT_0); CloseHandle(o.hEvent);
    io = CreateIoCompletionPort(h, NULL, 77, 1); memset(&o, 0, sizeof o); r = WriteFile(h, "zz", 2, NULL, &o);
    T("ghi xong báo qua cổng hoàn tất", io && (r || GetLastError() == ERROR_IO_PENDING) && GetQueuedCompletionStatus(io, &n, &key, &po, 1000) && po == &o && key == 77 && n == 2); CloseHandle(io); CloseHandle(h);
}

// ReadDirectoryChangesW, FindFirstChangeNotification, ReadFileEx
static BOOL saw(BYTE *b, DWORD n, DWORD action, const wchar_t *name) { for (DWORD at = 0; n;) { FILE_NOTIFY_INFORMATION *i = (void *)(b + at); if (i->Action == action && i->FileNameLength == wcslen(name) * 2 && !memcmp(i->FileName, name, i->FileNameLength)) return TRUE; if (!i->NextEntryOffset) break; at += i->NextEntryOffset; } return FALSE; }
static DWORD WINAPI late_write(void *a) { Sleep(60); put(a, "x"); return 0; }
static LONG done_n; static DWORD done_err, done_bytes; static void *done_ov;
static void CALLBACK on_done(DWORD e, DWORD n, OVERLAPPED *o) { done_n++; done_err = e; done_bytes = n; done_ov = o; }
static void watching(void) {
    CreateDirectoryA("canh", NULL); CreateDirectoryA("canh\\phu", NULL); BYTE __attribute__((aligned(8))) b[4096]; DWORD n = 0; OVERLAPPED o = { 0 }; o.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); const DWORD all = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE;
    HANDLE d = mk("canh", FILE_LIST_DIRECTORY, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED), t;
    T("ReadDirectoryChangesW bất đồng bộ", ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL) && WaitForSingleObject(o.hEvent, 30) == WAIT_TIMEOUT); put("canh\\moi.txt", "abc");
    T("báo tệp mới", WaitForSingleObject(o.hEvent, 3000) == 0 && GetOverlappedResult(d, &o, &n, FALSE) && saw(b, n, FILE_ACTION_ADDED, L"moi.txt"));
    T("yêu cầu tiếp theo", ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL)); Sleep(80); if (HasOverlappedIoCompleted(&o)) ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL); // phần ghi của tệp mới có thể tới riêng
    MoveFileA("canh\\moi.txt", "canh\\doi.txt"); T("báo đổi tên", GetOverlappedResult(d, &o, &n, TRUE) && saw(b, n, FILE_ACTION_RENAMED_OLD_NAME, L"moi.txt") && saw(b, n, FILE_ACTION_RENAMED_NEW_NAME, L"doi.txt"));
    ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL); put("canh\\phu\\sau.txt", "1"); T("thư mục con", GetOverlappedResult(d, &o, &n, TRUE) && saw(b, n, FILE_ACTION_ADDED, L"phu\\sau.txt")); Sleep(50);
    do { ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL); Sleep(30); } while (HasOverlappedIoCompleted(&o));
    CreateDirectoryA("canh\\phu2", NULL); GetOverlappedResult(d, &o, &n, TRUE); ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL); put("canh\\phu2\\a", "1"); T("thư mục con mới tạo cũng được canh", GetOverlappedResult(d, &o, &n, TRUE) && saw(b, n, FILE_ACTION_ADDED, L"phu2\\a"));
    do { ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o, NULL); Sleep(30); } while (HasOverlappedIoCompleted(&o));
    T("CancelIoEx", CancelIoEx(d, &o) && !GetOverlappedResult(d, &o, &n, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED);
    HANDLE port = CreateIoCompletionPort(d, NULL, 77, 1); ULONG_PTR key = 0; OVERLAPPED *po = NULL, o2 = { 0 }; ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o2, NULL); DeleteFileA("canh\\doi.txt"); T("qua cổng hoàn tất", GetQueuedCompletionStatus(port, &n, &key, &po, 3000) && key == 77 && po == &o2 && saw(b, n, FILE_ACTION_REMOVED, L"doi.txt"));
    ReadDirectoryChangesW(d, b, sizeof b, TRUE, all, NULL, &o2, NULL); CloseHandle(d); T("đóng handle thì yêu cầu kết thúc", !GetQueuedCompletionStatus(port, &n, &key, &po, 3000) && po == &o2); CloseHandle(port);
    d = mk("canh", FILE_LIST_DIRECTORY, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED); memset(&o2, 0, sizeof o2); ReadDirectoryChangesW(d, b, sizeof b, FALSE, all, NULL, &o2, on_done); put("canh\\apc.txt", "1"); DWORD r = SleepEx(3000, TRUE); T("hàm hoàn tất", r == WAIT_IO_COMPLETION && done_n == 1 && done_ov == &o2 && !done_err && saw(b, done_bytes, FILE_ACTION_ADDED, L"apc.txt")); CloseHandle(d);
    d = mk("canh", FILE_LIST_DIRECTORY, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); t = CreateThread(NULL, 0, late_write, "canh\\dong bo.txt", 0, NULL); T("ReadDirectoryChangesW đồng bộ", ReadDirectoryChangesW(d, b, sizeof b, FALSE, all, &n, NULL, NULL) && saw(b, n, FILE_ACTION_ADDED, L"dong bo.txt")); WaitForSingleObject(t, INFINITE); CloseHandle(t); CloseHandle(d);
    HANDLE f = mk("canh\\dong bo.txt", GENERIC_READ, 7, OPEN_EXISTING, 0); FAILS("không phải thư mục", ReadDirectoryChangesW(f, b, sizeof b, FALSE, all, &n, NULL, NULL), ERROR_INVALID_PARAMETER); CloseHandle(f);
    HANDLE c = FindFirstChangeNotificationA("canh", FALSE, FILE_NOTIFY_CHANGE_FILE_NAME); T("FindFirstChangeNotification", c != INVALID_HANDLE_VALUE && WaitForSingleObject(c, 30) == WAIT_TIMEOUT); put("canh\\lan1", "1"); T("có đổi thì bật", WaitForSingleObject(c, 3000) == 0); T("FindNextChangeNotification", FindNextChangeNotification(c) && WaitForSingleObject(c, 30) == WAIT_TIMEOUT); DeleteFileA("canh\\lan1"); T("lần nữa", WaitForSingleObject(c, 3000) == 0 && FindCloseChangeNotification(c));
    FAILS("canh thư mục không có", INVALID(FindFirstChangeNotificationA("khong co", FALSE, 1)), ERROR_FILE_NOT_FOUND);
    put("ex.bin", "0123456789"); f = mk("ex.bin", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, FILE_FLAG_OVERLAPPED); char x[8] = { 0 }; OVERLAPPED e = { 0 }; e.Offset = 3; done_n = 0; T("ReadFileEx chưa gọi ngay", ReadFileEx(f, x, 4, &e, on_done) && done_n == 0); T("ReadFileEx báo khi chờ", SleepEx(0, TRUE) == WAIT_IO_COMPLETION && done_n == 1 && done_bytes == 4 && !memcmp(x, "3456", 4)); e.Offset = 0; T("WriteFileEx", WriteFileEx(f, "AB", 2, &e, on_done) && SleepEx(0, TRUE) == WAIT_IO_COMPLETION && done_n == 2 && done_bytes == 2);
    e.Offset = 100; T("ReadFileEx quá cuối", ReadFileEx(f, x, 4, &e, on_done) && SleepEx(0, TRUE) == WAIT_IO_COMPLETION && done_err == ERROR_HANDLE_EOF); CloseHandle(f); CloseHandle(o.hEvent);
    const char *rm[] = { "canh\\phu\\sau.txt", "canh\\phu2\\a", "canh\\apc.txt", "canh\\dong bo.txt", "ex.bin" }; for (int i = 0; i < 5; i++) DeleteFileA(rm[i]); RemoveDirectoryA("canh\\phu"); RemoveDirectoryA("canh\\phu2"); T("dọn thư mục canh", RemoveDirectoryA("canh"));
}
static void volumes(void) {
    char v[100], p[10]; DWORD n; HANDLE h = FindFirstVolumeA(v, sizeof v); T("FindFirstVolume", h != INVALID_HANDLE_VALUE && !strncmp(v, "\\\\?\\Volume{", 11)); T("GetVolumePathNamesForVolumeName", GetVolumePathNamesForVolumeNameA(v, p, sizeof p, &n) && !strcmp(p, "C:\\") && !p[4]); int k = 1; while (FindNextVolumeA(h, v, sizeof v)) k++; T("FindNextVolume dừng đúng lỗi", k == 2 && GetLastError() == ERROR_NO_MORE_FILES && FindVolumeClose(h));
    put("a b.txt", "nguồn"); T("CopyFile2", CopyFile2(L"a b.txt", L"ban sao.txt", NULL) == S_OK && GetFileAttributesA("ban sao.txt") != INVALID_FILE_ATTRIBUTES); T("CopyFile2 thiếu nguồn", CopyFile2(L"khong", L"x", NULL) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)); WIN32_FIND_STREAM_DATA sd; h = FindFirstStreamW(L"a b.txt", FindStreamInfoStandard, &sd, 0); T("FindFirstStream", h != INVALID_HANDLE_VALUE && !wcscmp(sd.cStreamName, L"::$DATA")); FAILS("FindNextStream", FindNextStreamW(h, &sd), ERROR_HANDLE_EOF); FindClose(h); DeleteFileA("a b.txt"); DeleteFileA("ban sao.txt");
    struct { int a; char b[6]; } s = { 1234567, "vigil" }, r = { 0 }; char ini[300]; GetFullPathNameA("st.ini", 300, ini, NULL); T("PrivateProfileStruct", WritePrivateProfileStructA("s", "k", &s, sizeof s, ini) && GetPrivateProfileStructA("s", "k", &r, sizeof r, ini) && !memcmp(&s, &r, sizeof s) && !GetPrivateProfileStructA("s", "k", &r, 4, ini)); char sec[100]; T("WritePrivateProfileSection", WritePrivateProfileSectionA("t", "x=1\0y=hai\0", ini) && GetPrivateProfileSectionA("t", sec, 100, ini) == 10 && !memcmp(sec, "x=1\0y=hai\0", 11)); DeleteFileA(ini);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0); char dir[MAX_PATH + 40], tmp[MAX_PATH]; GetTempPathA(MAX_PATH, tmp); sprintf(dir, "%svigil-files-%lu", tmp, GetTickCount());
    T("thư mục thử", CreateDirectoryA(dir, NULL) && SetCurrentDirectoryA(dir));
    basic(); names(); dirs(); info(); locks(); maps(); async(); watching(); volumes(); misc();
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(L"*", &d); do DeleteFileW(d.cFileName); while (FindNextFileW(h, &d)); FindClose(h);
    SetCurrentDirectoryA(tmp); T("dọn thư mục thử", RemoveDirectoryA(dir));
    printf("files: %d phép thử, %d sai\n", total, bad); return bad;
}
