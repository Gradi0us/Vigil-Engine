// Thuộc tính, giờ, các lớp thông tin theo handle, liên kết cứng, dòng dữ liệu phụ của NTFS, thông tin ổ.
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

static void t_attributes(void) {
    static const DWORD v[] = { 0, FILE_ATTRIBUTE_NORMAL, FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_SYSTEM, FILE_ATTRIBUTE_READONLY, FILE_ATTRIBUTE_ARCHIVE, FILE_ATTRIBUTE_TEMPORARY, FILE_ATTRIBUTE_NOT_CONTENT_INDEXED, FILE_ATTRIBUTE_OFFLINE, 7, 7 | FILE_ATTRIBUTE_ARCHIVE, FILE_ATTRIBUTE_NORMAL | FILE_ATTRIBUTE_HIDDEN, FILE_ATTRIBUTE_DIRECTORY, FILE_ATTRIBUTE_COMPRESSED, FILE_ATTRIBUTE_SPARSE_FILE, 0x40000000 };
    enter("vpf_attr"); put("f", "x"); CreateDirectoryA("d", NULL);
    for (int i = 0; i < 16; i++) { B(nm("file set %lx", v[i]), SetFileAttributesA("f", v[i])); P_HR(nm("file get %lx", v[i]), GetFileAttributesA("f")); SetFileAttributesA("f", FILE_ATTRIBUTE_NORMAL); }
    for (int i = 0; i < 8; i++) { B(nm("directory set %lx", v[i]), SetFileAttributesA("d", v[i])); P_HR(nm("directory get %lx", v[i]), GetFileAttributesA("d")); SetFileAttributesA("d", FILE_ATTRIBUTE_NORMAL); }
    SetFileAttributesA("d", FILE_ATTRIBUTE_READONLY); OPEN("create inside a readonly directory", op("d\\x", GENERIC_WRITE, 0, CREATE_NEW, 0)); DeleteFileA("d\\x"); B("remove a readonly directory", RemoveDirectoryA("d")); SetFileAttributesA("d", FILE_ATTRIBUTE_NORMAL); CreateDirectoryA("d", NULL);
    static const char *const bad[] = { "zz", "zz\\a", "f*", "f?", "", "f\\", "f\\a", "d\\", "d\\.", "d\\..", ".", "..", "f.", "f ", "F", "d\\\\", "./f", "d/../f", "a<b", "a|b" };
    for (int i = 0; i < 20; i++) { SetLastError(P_UNSET); DWORD a = GetFileAttributesA(bad[i]), e = GetLastError(); printf("GetFileAttributes %d = %d | %ld\n", i, a == INVALID_FILE_ATTRIBUTES ? -1 : (int)(a & FILE_ATTRIBUTE_DIRECTORY), a == INVALID_FILE_ATTRIBUTES ? (long)e : 0L); }
    WIN32_FILE_ATTRIBUTE_DATA i; B("GetFileAttributesEx wildcard", GetFileAttributesExA("f*", GetFileExInfoStandard, &i)); B("GetFileAttributesEx bad level", GetFileAttributesExA("f", (GET_FILEEX_INFO_LEVELS)1, &i)); B("SetFileAttributes missing", SetFileAttributesA("zz", 0));
    SetFileAttributesA("f", FILE_ATTRIBUTE_HIDDEN); HANDLE h = op("f", GENERIC_WRITE, 0, OPEN_EXISTING, 0); DWORD n; WriteFile(h, "more", 4, &n, NULL); CloseHandle(h); P_HR("write turns ARCHIVE on", GetFileAttributesA("f"));
    B("copy hidden file", CopyFileA("f", "g", TRUE)); P_HR("copy keeps attributes", GetFileAttributesA("g")); B("move hidden file", MoveFileA("g", "m")); P_HR("move keeps attributes", GetFileAttributesA("m")); WIN32_FIND_DATAA fd; h = FindFirstFileA("m", &fd); P_HR("find shows attributes", VALID(h) ? fd.dwFileAttributes : 0); FindClose(h);
    h = op("m", FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, 7, OPEN_EXISTING, 0); FILE_BASIC_INFO b; memset(&b, 0, sizeof b); b.FileAttributes = FILE_ATTRIBUTE_SYSTEM; B("FileBasicInfo sets attributes", SetFileInformationByHandle(h, FileBasicInfo, &b, sizeof b)); P_HR("attributes now", GetFileAttributesA("m")); b.FileAttributes = 0; B("FileBasicInfo zero keeps", SetFileInformationByHandle(h, FileBasicInfo, &b, sizeof b)); P_HR("attributes kept", GetFileAttributesA("m")); CloseHandle(h);
    h = op("m", GENERIC_READ, 7, OPEN_EXISTING, 0); b.FileAttributes = FILE_ATTRIBUTE_HIDDEN; B("FileBasicInfo without the right", SetFileInformationByHandle(h, FileBasicInfo, &b, sizeof b)); CloseHandle(h);
    leave();
}

static ULONGLONG q(FILETIME f) { return (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime; }
static FILETIME ft(ULONGLONG v) { FILETIME f; f.dwLowDateTime = (DWORD)v; f.dwHighDateTime = (DWORD)(v >> 32); return f; }
#define C_ 125911584000000001ull /* 2000-01-01 */
#define A_ 127489823990000007ull
#define W_ 133536855092500003ull /* 2024-02-29 */
static void times(const char *name, const char *p) { WIN32_FILE_ATTRIBUTE_DATA i; if (!GetFileAttributesExA(p, GetFileExInfoStandard, &i)) { P_STR(name, "none"); return; } printf("%s = created %llu written %llu\n", name, q(i.ftCreationTime), q(i.ftLastWriteTime)); }
static void t_times(void) {
    enter("vpf_time"); put("f", "x"); FILETIME c = ft(C_), a = ft(A_), w = ft(W_), x, y, z; DWORD n; HANDLE h = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0);
    B("SetFileTime", SetFileTime(h, &c, &a, &w)); B("GetFileTime", GetFileTime(h, &x, &y, &z)); printf("GetFileTime values = %llu %llu %llu\n", q(x), q(y), q(z)); BY_HANDLE_FILE_INFORMATION bi; GetFileInformationByHandle(h, &bi); printf("by handle = %llu %llu\n", q(bi.ftCreationTime), q(bi.ftLastWriteTime)); FILE_BASIC_INFO b; GetFileInformationByHandleEx(h, FileBasicInfo, &b, sizeof b); printf("basic = %lld %lld\n", b.CreationTime.QuadPart, b.LastWriteTime.QuadPart);
    times("by name", "f"); WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA("f", &fd); printf("find = created %llu written %llu\n", q(fd.ftCreationTime), q(fd.ftLastWriteTime)); FindClose(fh);
    w = ft(0); B("zero leaves it alone", SetFileTime(h, NULL, NULL, &w)); GetFileTime(h, NULL, NULL, &z); P_NUM("written", q(z)); w = ft(1); B("time 1", SetFileTime(h, NULL, NULL, &w)); GetFileTime(h, NULL, NULL, &z); P_NUM("written 1", q(z)); w = ft(0x8000000000000000ull); B("negative time", SetFileTime(h, NULL, NULL, &w)); w = ft(159000000000000000ull); B("year 2104", SetFileTime(h, NULL, NULL, &w)); GetFileTime(h, NULL, NULL, &z); P_NUM("written 2104", q(z)); w = ft(600000000000000000ull); B("year 3502", SetFileTime(h, NULL, NULL, &w)); GetFileTime(h, NULL, NULL, &z); P_NUM("written 3502", q(z));
    w = ft(W_); SetFileTime(h, NULL, NULL, &w); w = ft(~0ull); B("all ones stops updates", SetFileTime(h, NULL, NULL, &w)); WriteFile(h, "yy", 2, &n, NULL); CloseHandle(h); times("after a write with updates stopped", "f"); h = op("f", GENERIC_WRITE, 7, OPEN_EXISTING, 0); WriteFile(h, "z", 1, &n, NULL); CloseHandle(h); WIN32_FILE_ATTRIBUTE_DATA i; GetFileAttributesExA("f", GetFileExInfoStandard, &i); B("a write moves the write time", q(i.ftLastWriteTime) > W_ + 10000000); P_NUM("a write keeps the creation time", q(i.ftCreationTime));
    h = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0); w = ft(W_); B("SetFileTime on read handle", SetFileTime(h, NULL, NULL, &w)); CloseHandle(h); h = op("f", FILE_WRITE_ATTRIBUTES, 7, OPEN_EXISTING, 0); B("SetFileTime with FILE_WRITE_ATTRIBUTES", SetFileTime(h, NULL, NULL, &w)); B("GetFileTime with FILE_WRITE_ATTRIBUTES", GetFileTime(h, NULL, NULL, &z)); CloseHandle(h);
    CopyFileA("f", "copy", TRUE); GetFileAttributesExA("copy", GetFileExInfoStandard, &i); P_NUM("copy keeps the write time", q(i.ftLastWriteTime)); B("copy gets a new creation time", q(i.ftCreationTime) != C_); MoveFileA("f", "moved"); times("move keeps both", "moved");
    CreateDirectoryA("d", NULL); h = op("d", FILE_WRITE_ATTRIBUTES, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); c = ft(C_); w = ft(W_); B("SetFileTime on a directory", SetFileTime(h, &c, NULL, &w)); CloseHandle(h); times("directory", "d"); put("d\\x", "1"); GetFileAttributesExA("d", GetFileExInfoStandard, &i); B("new entry moves the directory write time", q(i.ftLastWriteTime) > W_); 
    put("old", "x"); h = op("old", FILE_WRITE_ATTRIBUTES, 7, OPEN_EXISTING, 0); SetFileTime(h, &c, NULL, NULL); CloseHandle(h); DeleteFileA("old"); put("old", "y"); GetFileAttributesExA("old", GetFileExInfoStandard, &i); B("recreated name inherits the creation time", q(i.ftCreationTime) == C_); h = op("old", GENERIC_WRITE, 7, OPEN_EXISTING, 0); SetFileTime(h, &c, NULL, &w); CloseHandle(h); put("old", "zz"); GetFileAttributesExA("old", GetFileExInfoStandard, &i); P_NUM("create_always keeps the creation time", q(i.ftCreationTime));
    leave();
}

static void t_info_classes(void) {
    static __declspec(align(16)) unsigned char o[8192]; enter("vpf_info"); put("file.bin", "12345"); CreateDirectoryA("dir", NULL); put("dir\\b", "1"); put("dir\\A", "22"); CreateDirectoryA("dir\\c", NULL);
    HANDLE f = op("file.bin", GENERIC_READ, 7, OPEN_EXISTING, 0), d = op("dir", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS), p = NULL, pw = NULL; CreatePipe(&p, &pw, NULL, 0);
    for (int k = 0; k < 26; k++) { if (k == 13 || k == 19 || k == 20 || k == 24) continue; // giao thức mạng và lớp ít dùng
        B(nm("class %d file", k), GetFileInformationByHandleEx(f, (FILE_INFO_BY_HANDLE_CLASS)k, o, sizeof o)); B(nm("class %d file 1 byte", k), GetFileInformationByHandleEx(f, (FILE_INFO_BY_HANDLE_CLASS)k, o, 1)); B(nm("class %d directory", k), GetFileInformationByHandleEx(d, (FILE_INFO_BY_HANDLE_CLASS)k, o, sizeof o)); }
    B("standard info on a pipe", GetFileInformationByHandleEx(p, FileStandardInfo, o, sizeof o)); CloseHandle(p); CloseHandle(pw);
    FILE_STANDARD_INFO s; GetFileInformationByHandleEx(f, FileStandardInfo, &s, sizeof s); printf("standard = size %lld links %lu pending %d directory %d\n", s.EndOfFile.QuadPart, s.NumberOfLinks, s.DeletePending, s.Directory); GetFileInformationByHandleEx(d, FileStandardInfo, &s, sizeof s); printf("standard directory = size %lld links %lu directory %d\n", s.EndOfFile.QuadPart, s.NumberOfLinks, s.Directory);
    FILE_NAME_INFO *nmi = (FILE_NAME_INFO *)o; GetFileInformationByHandleEx(f, FileNameInfo, o, sizeof o); DWORD c = nmi->FileNameLength / 2; B("name starts with a separator", nmi->FileName[0] == L'\\'); nmi->FileName[c] = 0; P_WSTR("name ends with", c > 8 ? nmi->FileName + c - 8 : L"?"); B("name buffer too small", GetFileInformationByHandleEx(f, FileNameInfo, o, 12)); P_NUM("needed length is still given", nmi->FileNameLength == c * 2);
    FILE_STREAM_INFO *st = (FILE_STREAM_INFO *)o; memset(o, 0, sizeof o); GetFileInformationByHandleEx(f, FileStreamInfo, o, sizeof o); printf("stream = next %lu length %lu size %lld\n", st->NextEntryOffset, st->StreamNameLength, st->StreamSize.QuadPart); P_WSTR("stream name", st->StreamName);
    FILE_COMPRESSION_INFO ci; memset(&ci, 0, sizeof ci); GetFileInformationByHandleEx(f, FileCompressionInfo, &ci, sizeof ci); printf("compression = %lld format %u\n", ci.CompressedFileSize.QuadPart, ci.CompressionFormat); FILE_ATTRIBUTE_TAG_INFO ti; GetFileInformationByHandleEx(f, FileAttributeTagInfo, &ti, sizeof ti); printf("tag = %lx %lx\n", ti.FileAttributes, ti.ReparseTag);
    FILE_ID_INFO id; BY_HANDLE_FILE_INFORMATION bi; GetFileInformationByHandle(f, &bi); B("FileIdInfo", GetFileInformationByHandleEx(f, FileIdInfo, &id, sizeof id)); B("file id matches the index", *(ULONGLONG *)&id.FileId == ((ULONGLONG)bi.nFileIndexHigh << 32 | bi.nFileIndexLow)); B("serial matches", (DWORD)id.VolumeSerialNumber == bi.dwVolumeSerialNumber); HANDLE f2 = op("FILE.BIN", GENERIC_READ, 7, OPEN_EXISTING, 0); BY_HANDLE_FILE_INFORMATION b2; GetFileInformationByHandle(f2, &b2); B("same index from another handle", b2.nFileIndexLow == bi.nFileIndexLow && b2.nFileIndexHigh == bi.nFileIndexHigh); CloseHandle(f2);
    static const int list[] = { FileIdBothDirectoryInfo, FileFullDirectoryInfo };
    for (int k = 0; k < 2; k++) { char t[200] = ""; int turn = 0; while (GetFileInformationByHandleEx(d, (FILE_INFO_BY_HANDLE_CLASS)list[k], o, sizeof o) && turn++ < 5) for (unsigned char *e = o;; ) { DWORD len = *(DWORD *)(e + 60) / 2, at = k ? 68 : 104, next = *(DWORD *)e; wchar_t *w = (wchar_t *)(e + at); for (DWORD i = 0; i < len && strlen(t) < 180; i++) { size_t z = strlen(t); t[z] = (char)w[i]; t[z + 1] = 0; } sprintf(t + strlen(t), "(%lld) ", *(LONGLONG *)(e + 40)); if (!next) break; e += next; }
        P_NUM(nm("listing %d ends with", k), GetLastError()); P_STR(nm("listing %d", k), t); }
    B("restart listing", GetFileInformationByHandleEx(d, FileIdBothDirectoryRestartInfo, o, sizeof o)); B("listing buffer too small", GetFileInformationByHandleEx(d, FileIdBothDirectoryRestartInfo, o, 100)); CloseHandle(f); CloseHandle(d); leave();
}

static BOOL ren(HANDLE h, const wchar_t *to, int replace) { unsigned char b[1200]; FILE_RENAME_INFO *r = (FILE_RENAME_INFO *)b; memset(b, 0, sizeof b); r->ReplaceIfExists = (BOOLEAN)replace; r->FileNameLength = (DWORD)wcslen(to) * 2; wcscpy(r->FileName, to); return SetFileInformationByHandle(h, FileRenameInfo, r, sizeof b); }
static void t_rename_by_handle(void) {
    enter("vpf_ren"); put("a", "aa"); put("b", "bb"); wchar_t to[600]; HANDLE h = op("a", DELETE | GENERIC_READ, 7, OPEN_EXISTING, 0);
    GetFullPathNameW(L"b", 600, to, NULL); B("target exists", ren(h, to, 0)); B("target replaced", ren(h, to, 1)); slurp("content", "b"); B("old name gone", !exists("a")); GetFullPathNameW(L"c", 600, to, NULL); B("rename", ren(h, to, 0)); slurp("new name", "c"); B("relative name", ren(h, L"e", 0)); B("relative name exists", exists("e")); GetFullPathNameW(L"zz\\c", 600, to, NULL); B("missing directory", ren(h, to, 0)); CloseHandle(h);
    put("g", "x"); h = op("g", GENERIC_READ, 7, OPEN_EXISTING, 0); GetFullPathNameW(L"i", 600, to, NULL); B("without DELETE access", ren(h, to, 0)); CloseHandle(h); FILE_DISPOSITION_INFO di = { TRUE }; h = op("g", GENERIC_READ, 7, OPEN_EXISTING, 0); B("disposition without DELETE access", SetFileInformationByHandle(h, FileDispositionInfo, &di, sizeof di)); B("class that cannot be set", SetFileInformationByHandle(h, FileStandardInfo, &di, sizeof di)); CloseHandle(h); leave();
}

static void t_hard_links(void) {
    enter("vpf_link"); put("a", "one"); B("CreateHardLink", CreateHardLinkA("b", "a", NULL)); put("x", "y"); B("target name taken", CreateHardLinkA("x", "a", NULL)); B("source missing", CreateHardLinkA("c", "zz", NULL)); CreateDirectoryA("d", NULL); B("link to a directory", CreateHardLinkA("e", "d", NULL)); B("link in a missing directory", CreateHardLinkA("zz\\e", "a", NULL));
    HANDLE h = op("a", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), g = op("b", GENERIC_READ, 7, OPEN_EXISTING, 0); BY_HANDLE_FILE_INFORMATION i, k; memset(&i, 0, sizeof i); memset(&k, 1, sizeof k); GetFileInformationByHandle(h, &i); if (VALID(g)) GetFileInformationByHandle(g, &k); P_NUM("links", i.nNumberOfLinks); B("same file", i.nFileIndexLow == k.nFileIndexLow && i.nFileIndexHigh == k.nFileIndexHigh); if (VALID(g)) CloseHandle(g); DWORD n; WriteFile(h, "TWO!", 4, &n, NULL); slurp("written through the other name", "b");
    OPEN("sharing is per file, not per name", op("b", GENERIC_READ, 1, OPEN_EXISTING, 0)); CloseHandle(h); int names = 0; wchar_t w[600]; n = 600; h = FindFirstFileNameW(L"a", 0, &n, w); if (VALID(h)) { do { names++; n = 600; } while (FindNextFileNameW(h, &n, w)); P_NUM("name search ends with", GetLastError()); FindClose(h); } P_NUM("names found", names);
    B("delete one name", DeleteFileA("a")); slurp("other name still there", "b"); h = op("b", GENERIC_READ, 7, OPEN_EXISTING, 0); if (VALID(h)) { GetFileInformationByHandle(h, &i); P_NUM("links now", i.nNumberOfLinks); CloseHandle(h); } leave();
}

static void t_streams(void) { // Zone.Identifier và vài trình cài đặt dùng dòng dữ liệu phụ
    enter("vpf_ads"); put("f.txt", "main"); DWORD n; char b[32]; HANDLE h; OPEN("create a stream", op("f.txt:alt", GENERIC_WRITE, 0, CREATE_NEW, 0)); put("f.txt:alt", "second"); slurp("stream content", "f.txt:alt"); slurp("main content", "f.txt"); slurp("$DATA is the main stream", "f.txt::$DATA"); slurp("typed stream name", "f.txt:alt:$DATA");
    WIN32_FILE_ATTRIBUTE_DATA i; GetFileAttributesExA("f.txt", GetFileExInfoStandard, &i); P_NUM("size of the file", i.nFileSizeLow); OPEN("missing stream", op("f.txt:none", GENERIC_READ, 7, OPEN_EXISTING, 0)); OPEN("bad stream type", op("f.txt:alt:$BAD", GENERIC_READ, 7, OPEN_EXISTING, 0)); B("attributes of a stream", exists("f.txt:alt")); B("attributes of a missing stream", exists("f.txt:none"));
    WIN32_FIND_DATAA fd; int files = 0; h = FindFirstFileA("*", &fd); do if (fd.cFileName[0] != '.') files++; while (FindNextFileA(h, &fd)); FindClose(h); P_NUM("directory still has one entry", files);
    WIN32_FIND_STREAM_DATA sd; h = FindFirstStreamW(L"f.txt", FindStreamInfoStandard, &sd, 0); B("FindFirstStreamW", VALID(h)); if (VALID(h)) { int k = 0; do { P_WSTR(nm("stream %d", k), sd.cStreamName); P_NUM(nm("stream %d size", k++), sd.StreamSize.QuadPart); } while (k < 6 && FindNextStreamW(h, &sd)); P_NUM("streams end with", GetLastError()); FindClose(h); }
    CopyFileA("f.txt", "g.txt", TRUE); slurp("copy keeps the stream", "g.txt:alt"); MoveFileA("g.txt", "h.txt"); slurp("move keeps the stream", "h.txt:alt"); B("delete only the stream", DeleteFileA("f.txt:alt")); slurp("main after that", "f.txt"); OPEN("stream is gone", op("f.txt:alt", GENERIC_READ, 7, OPEN_EXISTING, 0)); DeleteFileA("h.txt"); B("streams go with the file", !exists("h.txt:alt") && !exists("h.txt"));
    put("new.txt:Zone.Identifier", "[ZoneTransfer]\r\nZoneId=3\r\n"); B("stream creates its file", exists("new.txt")); P_NUM("ini reads a stream", GetPrivateProfileIntA("ZoneTransfer", "ZoneId", -1, ".\\new.txt:Zone.Identifier")); CreateDirectoryA("d", NULL); put("d:s", "dir"); slurp("stream on a directory", "d:s"); h = op("new.txt", GENERIC_READ, 0, OPEN_EXISTING, 0); OPEN("stream opens while the main stream is exclusive", op("new.txt:Zone.Identifier", GENERIC_READ, 0, OPEN_EXISTING, 0)); if (VALID(h)) { ReadFile(h, b, 1, &n, NULL); CloseHandle(h); } leave();
}

static void t_volume(void) {
    enter("vpf_vol"); char cwd[MAX_PATH], root[4], fs[32] = "", big[600]; DWORD comp = 0, fl = 0, serial = 0, a, b, c, d; ULARGE_INTEGER x, y, z; GetCurrentDirectoryA(MAX_PATH, cwd); memcpy(root, cwd, 3); root[3] = 0;
    B("GetVolumeInformation", GetVolumeInformationA(root, NULL, 0, &serial, &comp, &fl, fs, 32)); P_STR("file system", fs); P_NUM("longest name", comp); B("serial is set", serial);
    static const struct { DWORD f; const char *n; } k[] = { { FILE_CASE_PRESERVED_NAMES, "case preserved" }, { FILE_CASE_SENSITIVE_SEARCH, "case sensitive search" }, { FILE_UNICODE_ON_DISK, "unicode" }, { FILE_PERSISTENT_ACLS, "acls" }, { FILE_NAMED_STREAMS, "named streams" }, { FILE_SUPPORTS_HARD_LINKS, "hard links" }, { FILE_SUPPORTS_REPARSE_POINTS, "reparse points" }, { FILE_SUPPORTS_SPARSE_FILES, "sparse" }, { FILE_READ_ONLY_VOLUME, "read only" }, { FILE_SUPPORTS_OBJECT_IDS, "object ids" }, { FILE_SUPPORTS_OPEN_BY_FILE_ID, "open by id" }, { FILE_SUPPORTS_TRANSACTIONS, "transactions" } };
    for (int i = 0; i < 12; i++) P_NUM(nm("flag %s", k[i].n), (fl & k[i].f) != 0);
    B("no separator", GetVolumeInformationA("C:", NULL, 0, NULL, NULL, NULL, fs, 32)); B("a directory", GetVolumeInformationA("C:\\Windows", NULL, 0, NULL, NULL, NULL, fs, 32)); B("a directory with separator", GetVolumeInformationA("C:\\Windows\\", NULL, 0, NULL, NULL, NULL, fs, 32)); B("missing drive", GetVolumeInformationA("Q:\\", NULL, 0, NULL, NULL, NULL, fs, 32)); B("null root", GetVolumeInformationA(NULL, NULL, 0, NULL, NULL, NULL, fs, 32)); B("small buffer", GetVolumeInformationA(root, NULL, 0, NULL, NULL, NULL, fs, 2));
    B("GetDiskFreeSpaceEx", GetDiskFreeSpaceExA(NULL, &x, &y, &z)); B("free is not above total", x.QuadPart <= y.QuadPart && z.QuadPart >= x.QuadPart); B("GetDiskFreeSpaceEx missing directory", GetDiskFreeSpaceExA("zz", &x, &y, &z)); put("f", "x"); B("GetDiskFreeSpaceEx on a file", GetDiskFreeSpaceExA("f", &x, &y, &z)); B("GetDiskFreeSpaceEx missing drive", GetDiskFreeSpaceExA("Q:\\", &x, &y, &z)); B("GetDiskFreeSpace", GetDiskFreeSpaceA(root, &a, &b, &c, &d)); B("cluster is a power of two", b && !((a * b) & (a * b - 1)) && b >= 512);
    static const char *const dt[] = { "C:\\", "C:", "C:\\Windows", "C:\\Windows\\", "Q:\\", "zz\\", "", "C", "\\\\?\\C:\\", "\\" }; for (int i = 0; i < 10; i++) P_NUM(nm("GetDriveType %d", i), GetDriveTypeA(dt[i])); P_NUM("GetDriveType NULL", GetDriveTypeA(NULL)); B("GetLogicalDrives has C", GetLogicalDrives() & 4); DWORD n = GetLogicalDriveStringsA(600, big); B("drive strings", n >= 4 && n % 4 == 0 && !big[n]); B("drive strings ask for size", GetLogicalDriveStringsA(0, NULL) == n + 1);
    B("GetVolumePathName", GetVolumePathNameA("f", big, 600)); P_NUM("its length", strlen(big)); B("GetVolumePathName small", GetVolumePathNameA("f", big, 2)); B("GetVolumeNameForVolumeMountPoint", GetVolumeNameForVolumeMountPointA(root, big, 600)); B("volume name form", !strncmp(big, "\\\\?\\Volume{", 11) && strlen(big) == 49 && big[48] == '\\'); B("volume name without separator", GetVolumeNameForVolumeMountPointA("C:", big, 600)); B("QueryDosDevice", QueryDosDeviceA("C:", big, 600)); B("device form", !strncmp(big, "\\Device\\", 8)); B("QueryDosDevice missing", QueryDosDeviceA("Q:", big, 600));
    HANDLE h = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0); DWORD s2 = 0; wchar_t wf[32] = L""; B("GetVolumeInformationByHandleW", GetVolumeInformationByHandleW(h, NULL, 0, &s2, &comp, &fl, wf, 32)); B("same serial", s2 == serial); wchar_t w[600]; n = GetFinalPathNameByHandleW(h, w, 600, 0); B("final path prefix", n > 6 && !wcsncmp(w, L"\\\\?\\", 4)); P_NUM("final path small buffer asks for one more", GetFinalPathNameByHandleW(h, w, 3, 0) == n + 1); n = GetFinalPathNameByHandleW(h, w, 600, VOLUME_NAME_NONE); B("final path no volume", n && w[0] == L'\\' && w[1] != L'\\'); n = GetFinalPathNameByHandleW(h, w, 600, VOLUME_NAME_NT); B("final path nt", !wcsncmp(w, L"\\Device\\", 8)); n = GetFinalPathNameByHandleW(h, w, 600, VOLUME_NAME_GUID); B("final path guid", !wcsncmp(w, L"\\\\?\\Volume{", 11)); CloseHandle(h);
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH); DWORD ty = 99; B("GetBinaryType of this program", GetBinaryTypeA(exe, &ty)); P_NUM("binary type matches", ty == (sizeof(void *) == 8 ? SCS_64BIT_BINARY : SCS_32BIT_BINARY)); B("GetBinaryType of a text file", GetBinaryTypeA("f", &ty)); B("GetBinaryType of a dll", GetBinaryTypeA("C:\\Windows\\System32\\kernel32.dll", &ty)); leave();
}

PROBE_MAIN({ "attributes", t_attributes }, { "times", t_times }, { "info_classes", t_info_classes }, { "rename_by_handle", t_rename_by_handle }, { "hard_links", t_hard_links }, { "streams", t_streams }, { "volume", t_volume })
