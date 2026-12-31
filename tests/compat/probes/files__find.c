// Liệt kê thư mục: mẫu ký tự đại diện, thứ tự, hoa thường, thông báo thay đổi.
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

static void list(const char *name, const wchar_t *pat) { // tên theo đúng thứ tự trả về
    WIN32_FIND_DATAW f; SetLastError(P_UNSET); HANDLE h = FindFirstFileW(pat, &f); if (!VALID(h)) { printf("%s : error %lu\n", name, GetLastError()); return; }
    printf("%s :", name); int n = 0; do { printf(" ["); for (wchar_t *p = f.cFileName; *p; p++) if (*p >= 32 && *p < 127) printf("%c", (char)*p); else printf("\\u%04x", *p); printf("]"); } while (++n < 60 && FindNextFileW(h, &f)); printf(" %lu\n", n < 60 ? GetLastError() : 0); FindClose(h);
}
static void mkw(const wchar_t *p) { HANDLE h = CreateFileW(p, GENERIC_WRITE, 7, NULL, CREATE_NEW, 0, NULL); if (VALID(h)) CloseHandle(h); else printf("#skip create\n"); }

static void t_patterns(void) {
    static const wchar_t *const f[] = { L"a", L"a.txt", L"ab.txt", L"abc.txt", L"abc", L"readme.TXT", L"b.dat", L"b.x.y", L"x.y", L"1", L"10", L"2", L"q.q" }, *const p[] = { L"*", L"*.*", L"*.", L"*.txt", L"*.TXT", L"?", L"??", L"???", L"????????", L"?.*", L"??.txt", L"???.txt", L"a*", L"a?", L"a??", L"a*.txt", L"*b*", L"*.?", L"*.*.*", L"*.*.", L"a.*", L"abc.*", L"abc.", L"abc.?", L"b.*", L"b.x*", L"x.y.*", L"*.t*t", L"**", L"*?", L"?*", L"*a.txt", L"*.txt ", L"abc ", L"*. ", L"a.txt.", L"a.tx?", L"a.txt?", L"a.txt??", L"[a]*", L"1*", L".", L"..", L".\\*", L".\\..\\pat\\q*", L"q", L"q.", L"q.q\\", L"q.q\\*", L"zz", L"zz\\*", L"zz*", L"a<b", L"\"", L"" };
    enter("vpf_pat"); CreateDirectoryA("pat", NULL); SetCurrentDirectoryA("pat"); for (int i = 0; i < (int)(sizeof f / sizeof *f); i++) mkw(f[i]); 
    for (int i = 0; i < (int)(sizeof p / sizeof *p); i++) { char t[40]; WideCharToMultiByte(CP_ACP, 0, p[i], -1, t, 40, NULL, NULL); list(nm("pattern %d \"%s\"", i, t), p[i]); } SetCurrentDirectoryA(".."); leave();
}

static void t_order(void) { // NTFS xếp theo chữ hoa, nên dấu gạch dưới đứng sau Z
    static const wchar_t *const f[] = { L"b", L"A", L"a_b", L"aB", L"ac", L"AA", L"_x", L"-x", L"!x", L"#x", L"(x)", L"[x]", L"~x", L"0", L"9", L"10", L"z", L"Z1", L".dot", L"x y", L"x-y", L"x_y", L"xy", L"x.y", L"\u00e9", L"\u00c8", L"\u1ec7", L"\u3042", L"\u0131", L"^x", L"`x", L"{x}" };
    enter("vpf_ord"); for (int i = 0; i < (int)(sizeof f / sizeof *f); i++) mkw(f[i]); list("whole order", L"*"); list("x order", L"x*"); list("a order", L"a*"); leave();
}

static void t_case(void) {
    enter("vpf_case"); mkw(L"MixedCase.Txt"); mkw(L"\u00c9t\u00e9"); mkw(L"\u1ec7m"); mkw(L"\u0130x"); mkw(L"stra\u00dfe"); wchar_t w[600]; char a[600];
    B("lower", exists("mixedcase.txt")); B("upper", exists("MIXEDCASE.TXT")); OPEN("create_new in another case", op("MIXEDCASE.txt", GENERIC_WRITE, 7, CREATE_NEW, 0)); OPEN("create_always in another case", op("mixedCASE.txt", GENERIC_WRITE, 7, CREATE_ALWAYS, 0)); list("stored name", L"mIXEDcASE.tXT");
    B("latin upper", GetFileAttributesW(L"\u00c9T\u00c9") != INVALID_FILE_ATTRIBUTES); B("vietnamese upper", GetFileAttributesW(L"\u1ec6M") != INVALID_FILE_ATTRIBUTES); B("dotted I is not i", GetFileAttributesW(L"ix") != INVALID_FILE_ATTRIBUTES); B("sharp s is not ss", GetFileAttributesW(L"strasse") != INVALID_FILE_ATTRIBUTES); B("decomposed form is another name", GetFileAttributesW(L"E\u0301te\u0301") != INVALID_FILE_ATTRIBUTES);
    HANDLE h = op("MIXEDCASE.TXT", GENERIC_READ, 7, OPEN_EXISTING, 0); DWORD n = GetFinalPathNameByHandleW(h, w, 600, 0); P_WSTR("final path has the stored case", n > 13 ? w + n - 13 : L"?"); CloseHandle(h); n = GetLongPathNameA("MIXEDCASE.TXT", a, 600); P_STR("GetLongPathName", n ? a : "fail"); P_VAL("GetLongPathName length query", GetLongPathNameA("MIXEDCASE.TXT", NULL, 0)); P_VAL("GetLongPathName small", GetLongPathNameA("MIXEDCASE.TXT", a, 3)); B("GetLongPathName missing", GetLongPathNameA("zz", a, 600)); B("GetShortPathName", GetShortPathNameA("MIXEDCASE.TXT", a, 600)); B("GetShortPathName missing", GetShortPathNameA("zz", a, 600)); leave();
}

static void t_find_ex(void) {
    enter("vpf_ex"); CreateDirectoryA("d", NULL); put("f", "12345"); put("Up", "1"); WIN32_FIND_DATAA f; HANDLE h; int n;
    static const DWORD fl[] = { 0, FIND_FIRST_EX_CASE_SENSITIVE, FIND_FIRST_EX_LARGE_FETCH, 0x80 };
    for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) { SetLastError(P_UNSET); h = FindFirstFileExA("up", k ? FindExInfoBasic : FindExInfoStandard, &f, FindExSearchNameMatch, NULL, fl[i]); printf("info %d flags %lx = %d | %ld\n", k, fl[i], VALID(h), VALID(h) ? 0L : (long)GetLastError()); if (VALID(h)) FindClose(h); }
    h = FindFirstFileExA("*", FindExInfoBasic, &f, FindExSearchLimitToDirectories, NULL, 0); n = 0; if (VALID(h)) { do n++; while (FindNextFileA(h, &f)); FindClose(h); } P_NUM("limit to directories still lists files", n); B("bad info level", VALID(FindFirstFileExA("*", (FINDEX_INFO_LEVELS)5, &f, FindExSearchNameMatch, NULL, 0))); B("bad search op", VALID(FindFirstFileExA("*", FindExInfoBasic, &f, (FINDEX_SEARCH_OPS)9, NULL, 0))); B("search filter must be null", VALID(FindFirstFileExA("*", FindExInfoBasic, &f, FindExSearchNameMatch, &f, 0)));
    memset(&f, 0x55, sizeof f); h = FindFirstFileExA("f", FindExInfoBasic, &f, FindExSearchNameMatch, NULL, 0); printf("data = attr %lx size %lu %lu reserved %lu alternate %d\n", f.dwFileAttributes, f.nFileSizeHigh, f.nFileSizeLow, f.dwReserved0 == 0x55555555 ? 0 : f.dwReserved0, f.cAlternateFileName[0]); B("next after a single match", FindNextFileA(h, &f)); B("next again", FindNextFileA(h, &f)); B("FindClose", FindClose(h)); B("FindClose invalid", FindClose(INVALID_HANDLE_VALUE)); B("FindNextFile invalid", FindNextFileA(INVALID_HANDLE_VALUE, &f)); h = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0); B("FindNextFile on a file handle", FindNextFileA(h, &f)); CloseHandle(h);
    h = FindFirstFileA("d\\*", &f); P_STR("empty directory first", VALID(h) ? f.cFileName : "none"); B("empty directory second", FindNextFileA(h, &f)); P_STR("second", f.cFileName); B("empty directory third", FindNextFileA(h, &f)); FindClose(h); h = FindFirstFileA("d", &f); P_HR("directory entry", f.dwFileAttributes); P_NUM("directory size", f.nFileSizeLow); FindClose(h); B("no match in empty directory", VALID(FindFirstFileA("d\\x*", &f))); h = FindFirstFileA("C:\\*", &f); P_NUM("root has no dot entry", VALID(h) && strcmp(f.cFileName, ".") != 0); FindClose(h); B("root itself", VALID(FindFirstFileA("C:\\", &f)));
    // tệp thêm trong lúc đang liệt kê không làm hỏng lượt duyệt
    h = FindFirstFileA("*", &f); for (int i = 0; i < 40; i++) put(nm("n%02d", i), "x"); n = 1; while (FindNextFileA(h, &f)) n++; B("listing survives new files", n >= 5); FindClose(h); h = FindFirstFileA("n*", &f); n = 0; do n += DeleteFileA(f.cFileName); while (FindNextFileA(h, &f)); FindClose(h); P_NUM("delete while listing", n); leave();
}

// Gom mọi thông báo trong một quãng ngắn thành tập hành động theo tên, vì Windows có thể gộp hoặc lặp
static __declspec(align(8)) BYTE nb[8192];
static void watch(const char *name, DWORD filter, BOOL tree, int step) {
    HANDLE d = op("w", FILE_LIST_DIRECTORY, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED), h; OVERLAPPED o; char seen[24][80]; int n = 0; memset(&o, 0, sizeof o); o.hEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
    BOOL ok = ReadDirectoryChangesW(d, nb, sizeof nb, tree, filter, NULL, &o, NULL); if (!ok) { printf("%s : error %lu\n", name, GetLastError()); CloseHandle(d); CloseHandle(o.hEvent); return; }
    switch (step) { case 0: put("w\\new", ""); break; case 1: put("w\\f", "longer content"); break; case 2: MoveFileA("w\\f", "w\\g"); MoveFileA("w\\g", "w\\f"); break; case 3: DeleteFileA("w\\new"); break; case 4: CreateDirectoryA("w\\sub2", NULL); break; case 5: put("w\\sub\\in", ""); break; case 6: SetFileAttributesA("w\\f", FILE_ATTRIBUTE_HIDDEN); SetFileAttributesA("w\\f", FILE_ATTRIBUTE_NORMAL); break; case 7: h = op("w\\f", GENERIC_WRITE, 7, OPEN_EXISTING, 0); { FILETIME t = { 0x1000, 0x01D00000 }; SetFileTime(h, NULL, NULL, &t); } CloseHandle(h); break; case 8: MoveFileA("w\\f", "f_out"); MoveFileA("f_out", "w\\f"); break; case 9: RemoveDirectoryA("w\\sub2"); break; case 10: MoveFileA("w\\sub", "w\\sub3"); MoveFileA("w\\sub3", "w\\sub"); break; }
    while (WaitForSingleObject(o.hEvent, 250) == WAIT_OBJECT_0) { DWORD got = 0; if (!GetOverlappedResult(d, &o, &got, FALSE)) break;
        for (BYTE *p = nb; got;) { FILE_NOTIFY_INFORMATION *i = (FILE_NOTIFY_INFORMATION *)p; char t[80]; int k = 0, c = sprintf(t, "%lu:", i->Action); for (DWORD j = 0; j < i->FileNameLength / 2 && c < 78; j++) t[c++] = (char)i->FileName[j]; t[c] = 0; while (k < n && strcmp(seen[k], t)) k++; if (k == n && n < 24) strcpy(seen[n++], t); if (!i->NextEntryOffset) break; p += i->NextEntryOffset; }
        if (!ReadDirectoryChangesW(d, nb, sizeof nb, tree, filter, NULL, &o, NULL)) break; }
    CancelIo(d); CloseHandle(d); WaitForSingleObject(o.hEvent, 100); CloseHandle(o.hEvent); printf("%s :", name); for (int i = 0; i < n; i++) printf(" %s", seen[i]); printf("\n");
}
static void t_notify(void) {
    enter("vpf_note"); CreateDirectoryA("w", NULL); CreateDirectoryA("w\\sub", NULL); put("w\\f", "x"); const DWORD all = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_ATTRIBUTES;
    watch("create", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 0); watch("write size", FILE_NOTIFY_CHANGE_SIZE, FALSE, 1); watch("write time", FILE_NOTIFY_CHANGE_LAST_WRITE, FALSE, 1); watch("rename", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 2); watch("delete", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 3); watch("new directory", FILE_NOTIFY_CHANGE_DIR_NAME, FALSE, 4); watch("new directory with file filter", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 9); watch("subtree", FILE_NOTIFY_CHANGE_FILE_NAME, TRUE, 5); DeleteFileA("w\\sub\\in"); watch("subtree off", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 5); watch("attributes", FILE_NOTIFY_CHANGE_ATTRIBUTES, FALSE, 6); watch("attributes with name filter", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 6); watch("set time", FILE_NOTIFY_CHANGE_LAST_WRITE, FALSE, 7); watch("moved out and in", FILE_NOTIFY_CHANGE_FILE_NAME, FALSE, 8); watch("rename directory", FILE_NOTIFY_CHANGE_DIR_NAME, FALSE, 10); watch("all delete", all, TRUE, 3); watch("no filter", 0, FALSE, 0); watch("unknown filter", 0x80000000, FALSE, 0);
    HANDLE f = op("w\\f", GENERIC_READ, 7, OPEN_EXISTING, 0), d; DWORD n; B("on a file", ReadDirectoryChangesW(f, nb, sizeof nb, FALSE, 1, &n, NULL, NULL)); CloseHandle(f); d = op("w", FILE_READ_ATTRIBUTES, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED); OVERLAPPED o; memset(&o, 0, sizeof o); B("without the list right", ReadDirectoryChangesW(d, nb, sizeof nb, FALSE, 1, NULL, &o, NULL)); CloseHandle(d);
    // vùng đệm không đủ: báo xong với 0 byte
    d = op("w", FILE_LIST_DIRECTORY, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED); memset(&o, 0, sizeof o); o.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL); ReadDirectoryChangesW(d, nb, 8, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME, NULL, &o, NULL); put("w\\quite a long name for the buffer", ""); P_NUM("tiny buffer completes", WaitForSingleObject(o.hEvent, 1000)); n = 9; B("tiny buffer result", GetOverlappedResult(d, &o, &n, FALSE)); P_NUM("tiny buffer bytes", n);
    ResetEvent(o.hEvent); ReadDirectoryChangesW(d, nb, sizeof nb, FALSE, FILE_NOTIFY_CHANGE_DIR_NAME, NULL, &o, NULL); B("CancelIoEx", CancelIoEx(d, NULL)); P_NUM("cancel completes", WaitForSingleObject(o.hEvent, 1000)); B("cancelled result", GetOverlappedResult(d, &o, &n, FALSE)); CloseHandle(d); CloseHandle(o.hEvent);
    HANDLE c = FindFirstChangeNotificationA("w", FALSE, FILE_NOTIFY_CHANGE_ATTRIBUTES); B("FindFirstChangeNotification", VALID(c)); P_NUM("quiet", WaitForSingleObject(c, 20)); SetFileAttributesA("w\\f", FILE_ATTRIBUTE_SYSTEM); P_NUM("attribute change", WaitForSingleObject(c, 1000)); B("FindNext", FindNextChangeNotification(c)); B("close", FindCloseChangeNotification(c)); B("missing directory", VALID(FindFirstChangeNotificationA("zz", FALSE, 1))); B("a file", VALID(FindFirstChangeNotificationA("w\\f", FALSE, 1))); B("zero filter", VALID(FindFirstChangeNotificationA("w", FALSE, 0))); B("close invalid", FindCloseChangeNotification(INVALID_HANDLE_VALUE)); leave();
}

PROBE_MAIN({ "patterns", t_patterns }, { "order", t_order }, { "case", t_case }, { "find_ex", t_find_ex }, { "notify", t_notify })
