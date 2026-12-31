// Đường dẫn: GetFullPathName, chấm và cách ở cuối tên, đường dài, PathCch, Path của shlwapi, thư mục đã biết và biến môi trường.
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
#include <pathcch.h>
#include <shlobj.h>
#include <shlwapi.h>
#pragma comment(lib, "pathcch.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

static void t_full_path(void) {
    static const wchar_t *const v[] = { L"C:\\a\\..\\..\\b", L"C:/a//b/", L"C:\\a\\b.", L"C:\\a\\b ", L"C:\\a\\b. . .", L"C:\\a.\\b", L"C:\\a \\b", L"C:\\a..\\b", L"C:\\a\\...", L"C:\\a\\...\\b", L"C:\\a\\.b", L"C:\\a\\. ", L"C:\\", L"C:\\.", L"C:\\..", L"C:\\a\\", L"C:\\a\\.\\", L"c:\\x", L"C:\\a*?<>|", L"C:\\a:b", L"\\\\srv\\share", L"\\\\srv\\share\\", L"\\\\srv\\share\\x\\..\\..\\..\\y", L"\\\\srv", L"\\\\srv\\", L"//srv/share/a", L"\\\\?\\C:\\a\\..\\b.", L"\\\\?\\C:/a", L"\\\\?\\", L"\\\\.\\C:\\a\\..\\..\\b", L"\\\\.\\COM1", L"\\\\.\\pipe\\x\\..\\y", L"\\??\\C:\\x", L"C:\\con", L"C:\\nul", L"C:\\nul.txt", L"C:\\com1.log", L"C:\\a\\aux", L"nul", L"NUL ", L"nul:", L"com1", L"COM1:", L"lpt1.txt", L"conin$", L"CONOUT$", L"C:\\\\\\a", L"C:\\a\tb" };
    for (int i = 0; i < (int)(sizeof v / sizeof *v); i++) { wchar_t o[400] = L"", *part = (wchar_t *)1; SetLastError(P_UNSET); DWORD n = GetFullPathNameW(v[i], 400, o, &part); P_WSTR(nm("full %d", i), o); printf("full %d length = %lu part %d\n", i, n, part == NULL ? -1 : part >= o && part < o + 400 ? (int)(part - o) : -2); }
    wchar_t cwd[400], o[600], *part; DWORD c = GetCurrentDirectoryW(400, cwd); // phần sau thư mục hiện tại
    static const wchar_t *const r[] = { L"x", L".", L".\\x", L"x\\..\\y\\", L"x.", L"x ", L" x", L"x/y", L"...", L"x\\.\\.\\y", L"a*b" }; for (int i = 0; i < 11; i++) { DWORD n = GetFullPathNameW(r[i], 600, o, &part); if (n >= c && !_wcsnicmp(o, cwd, c)) P_WSTR(nm("relative %d", i), o + c); else P_WSTR(nm("relative %d elsewhere", i), L""); }
    wchar_t dr[8] = { cwd[0], L':', L'x', 0 }; GetFullPathNameW(dr, 600, o, NULL); B("drive relative", !_wcsnicmp(o, cwd, c) && !wcscmp(o + c, L"\\x")); GetFullPathNameW(L"\\r\\x", 600, o, NULL); P_WSTR("root relative", o + 1); GetFullPathNameW(L"1:\\x", 600, o, NULL); P_NUM("digit drive is relative", o[0] == cwd[0]);
    P_VAL("empty name", GetFullPathNameW(L"", 600, o, NULL)); P_VAL("exact room", GetFullPathNameW(L"C:\\abc", 7, o, NULL)); P_VAL("one short", GetFullPathNameW(L"C:\\abc", 6, o, NULL)); P_VAL("no buffer", GetFullPathNameW(L"C:\\abc", 0, NULL, NULL)); char a[64]; P_VAL("ansi", GetFullPathNameA("C:\\abc\\..\\d", 64, a, NULL)); P_STR("ansi value", a);
}

static void t_odd_names(void) {
    enter("vpf_odd"); put("dot.", "1"); put("space ", "2"); put(" lead", "3"); put("two..", "4"); put("mid. .txt", "5"); CreateDirectoryA("dir.", NULL); CreateDirectoryA("dsp ", NULL); WIN32_FIND_DATAA f; char t[400] = ""; HANDLE h = FindFirstFileA("*", &f); do if (f.cFileName[0] != '.') sprintf(t + strlen(t), "[%s]", f.cFileName); while (FindNextFileA(h, &f)); FindClose(h); P_STR("names on disk", t);
    B("dot", exists("dot")); B("dots after", exists("dot...")); B("space after", exists("dot ")); B("mixed after", exists("dot. . ")); B("without leading space", exists("lead")); B("directory with dots inside a path", exists("dir.\\")); put("dir\\x", "in"); B("dots on a middle part", exists("dir.\\x")); B("two dots on a middle part", exists("dir..\\x")); B("space on a middle part", exists("dir \\x")); B("dot segments", exists("dir\\.\\..\\dir\\x")); B("missing segment then back", exists("zz\\..\\dot")); B("file then back", exists("dot\\..\\dot")); B("double separators", exists("dir\\\\\\x")); B("forward slashes", exists("dir/x"));
    wchar_t raw[1100]; wcscpy(raw, work); wcscat(raw, L"\\raw."); h = CreateFileW(raw, GENERIC_WRITE, 7, NULL, CREATE_NEW, 0, NULL); B("raw name with dot", VALID(h)); if (VALID(h)) CloseHandle(h); B("not reachable by plain name", exists("raw.")); B("reachable by raw name", GetFileAttributesW(raw) != INVALID_FILE_ATTRIBUTES); h = FindFirstFileA("raw*", &f); P_STR("find shows it", VALID(h) ? f.cFileName : "none"); FindClose(h); B("DeleteFile raw", DeleteFileW(raw));
    wcscpy(raw, work); wcscat(raw, L"\\dir/x"); B("raw path does not take forward slashes", GetFileAttributesW(raw) != INVALID_FILE_ATTRIBUTES); wcscpy(raw, work); wcscat(raw, L"\\dir\\..\\dot"); B("raw path does not fold dots", GetFileAttributesW(raw) != INVALID_FILE_ATTRIBUTES); wcscpy(raw, work); raw[2] = L'.'; wcscat(raw, L"\\dot"); B("device prefix works for files", GetFileAttributesW(raw) != INVALID_FILE_ATTRIBUTES); leave();
}

static void t_long_paths(void) {
    enter("vpf_long"); wchar_t p[1600], q[1600]; char part[300]; wcscpy(p, work); int made = 0; for (int i = 0; i < 6; i++) { wcscat(p, L"\\"); for (int k = 0; k < 60; k++) wcscat(p, L"p"); made += CreateDirectoryW(p, NULL); } P_NUM("raw directories made", made); wcscat(p, L"\\file"); B("path is long", wcslen(p) > 380); HANDLE h = CreateFileW(p, GENERIC_WRITE, 7, NULL, CREATE_NEW, 0, NULL); B("raw long file", VALID(h)); if (VALID(h)) CloseHandle(h); B("raw attributes", GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES);
    OPEN("plain long file", CreateFileW(p + 4, GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, NULL)); B("plain attributes", GetFileAttributesW(p + 4) != INVALID_FILE_ATTRIBUTES); B("plain delete", DeleteFileW(p + 4)); wcscpy(q, p + 4); wcscat(q, L"2"); B("plain move", MoveFileW(p + 4, q)); WIN32_FIND_DATAW f; B("plain find", VALID(FindFirstFileW(p + 4, &f))); h = FindFirstFileW(p, &f); B("raw find", VALID(h)); if (VALID(h)) FindClose(h); P_NUM("GetFullPathName does not limit", GetFullPathNameW(p + 4, 1600, q, NULL) == wcslen(p + 4)); wcscpy(q, p + 4); *wcsrchr(q, L'\\') = 0; B("SetCurrentDirectory long", SetCurrentDirectoryW(q)); B("LoadLibrary long", LoadLibraryW(p + 4)); B("CreateFile2 long", VALID(CreateFile2(p + 4, GENERIC_READ, 7, OPEN_EXISTING, NULL)));
    memset(part, 'n', 256); part[255] = 0; OPEN("255 characters", op(part, GENERIC_WRITE, 7, CREATE_NEW, 0)); memset(part, 'n', 256); part[256] = 0; OPEN("256 characters", op(part, GENERIC_WRITE, 7, CREATE_NEW, 0)); wcscpy(q, work); wcscat(q, L"\\"); { size_t k = wcslen(q); for (int i = 0; i < 255; i++) q[k + i] = L'n'; q[k + 255] = 0; h = CreateFileW(q, GENERIC_WRITE, 7, NULL, CREATE_NEW, 0, NULL); B("raw 255 characters", VALID(h)); if (VALID(h)) CloseHandle(h); q[k + 255] = L'n'; q[k + 256] = 0; h = CreateFileW(q, GENERIC_WRITE, 7, NULL, CREATE_NEW, 0, NULL); B("raw 256 characters", VALID(h)); if (VALID(h)) CloseHandle(h); }
    static const int len[] = { 246, 247, 248, 249, 258, 259, 260, 261 }; // độ dài cả đường dẫn, không kể số 0
    for (int i = 0; i < 8; i++) { wcscpy(q, work + 4); wcscat(q, L"\\"); size_t k = wcslen(q); if ((int)k >= len[i] - 1) { P_SKIP("limits"); break; } for (; (int)k < len[i]; k++) q[k] = L'k'; q[k] = 0; B(nm("CreateDirectory %d", len[i]), CreateDirectoryW(q, NULL)); RemoveDirectoryW(q); h = CreateFileW(q, GENERIC_WRITE, 7, NULL, CREATE_NEW, 0, NULL); B(nm("CreateFile %d", len[i]), VALID(h)); if (VALID(h)) { CloseHandle(h); DeleteFileW(q); } }
    char t[MAX_PATH]; P_VAL("GetTempFileName prefix is cut to three", GetTempFileNameA(".", "abcdef", 0x1234, t)); P_STR("made up name", strrchr(t, '\\') ? strrchr(t, '\\') + 1 : t); P_NUM("not created when a number is given", exists(t)); B("GetTempFileName creates", GetTempFileNameA(".", "vp", 0, t)); P_NUM("exists", exists(t)); P_NUM("GetTempFileName missing directory", GetTempFileNameA("zz", "vp", 0, t)); P_NUM("error", GetLastError()); leave();
}

static void cch(const char *name, HRESULT r, const wchar_t *o) { P_HR(name, r); P_WSTR(nm("%s value", name), o); }
static void t_pathcch(void) {
    static const wchar_t *const v[] = { L"C:\\a\\..\\b", L"C:\\a\\.\\b\\", L"C:\\..\\..\\a", L"a\\..\\b", L"..\\a", L"C:\\a.\\b. ", L"\\\\srv\\share\\..\\a", L"\\\\?\\C:\\a\\..\\b", L"", L"C:", L"C:\\", L"\\a\\..", L"C:\\a\\b\\..\\..\\..", L"C:/a/../b", L"\\\\?\\UNC\\s\\h\\x", L"a.", L".." }; wchar_t o[600]; const wchar_t *e; wchar_t *a;
    for (int i = 0; i < 17; i++) { o[0] = 0; cch(nm("PathCchCanonicalize %d", i), PathCchCanonicalize(o, 600, v[i]), o); e = NULL; P_HR(nm("PathCchSkipRoot %d", i), PathCchSkipRoot(v[i], &e)); P_NUM(nm("PathCchSkipRoot %d offset", i), e ? (int)(e - v[i]) : -1); P_NUM(nm("PathCchIsRoot %d", i), PathCchIsRoot(v[i])); wcscpy(o, v[i]); cch(nm("PathCchRemoveFileSpec %d", i), PathCchRemoveFileSpec(o, 600), o); wcscpy(o, v[i]); cch(nm("PathCchStripToRoot %d", i), PathCchStripToRoot(o, 600), o); wcscpy(o, v[i]); cch(nm("PathCchStripPrefix %d", i), PathCchStripPrefix(o, 600), o); wcscpy(o, v[i]); cch(nm("PathCchRemoveBackslash %d", i), PathCchRemoveBackslash(o, 600), o); wcscpy(o, v[i]); cch(nm("PathCchAddBackslash %d", i), PathCchAddBackslash(o, 600), o); }
    static const wchar_t *const c[][2] = { { L"C:\\a", L"b" }, { L"C:\\a\\", L"\\b" }, { L"C:\\a", L"D:\\b" }, { L"C:\\a", L"..\\b" }, { L"C:\\a", L"" }, { L"", L"b" }, { L"C:\\a", L"\\\\s\\h" }, { L"C:", L"b" }, { L"a", L"b" }, { L"C:\\a", L"b/c" } }; for (int i = 0; i < 10; i++) { o[0] = 0; cch(nm("PathCchCombine %d", i), PathCchCombine(o, 600, c[i][0], c[i][1]), o); wcscpy(o, c[i][0]); cch(nm("PathCchAppend %d", i), PathCchAppend(o, 600, c[i][1]), o); }
    P_HR("PathCchCombine small", PathCchCombine(o, 4, L"C:\\a", L"b")); P_WSTR("small value", o); P_HR("PathCchCombine null", PathCchCombine(o, 600, NULL, NULL)); static const wchar_t *const x[] = { L"a.txt", L"a", L"a.b.c", L"C:\\d.e\\a", L".x", L"a.", L"C:\\a.b\\" }; for (int i = 0; i < 7; i++) { e = NULL; PathCchFindExtension(x[i], 600, &e); P_NUM(nm("PathCchFindExtension %d", i), e ? (int)(e - x[i]) : -1); wcscpy(o, x[i]); cch(nm("PathCchRenameExtension %d", i), PathCchRenameExtension(o, 600, L".new"), o); wcscpy(o, x[i]); cch(nm("PathCchAddExtension %d", i), PathCchAddExtension(o, 600, L"add"), o); wcscpy(o, x[i]); cch(nm("PathCchRemoveExtension %d", i), PathCchRemoveExtension(o, 600), o); }
    a = NULL; P_HR("PathAllocCombine", PathAllocCombine(L"C:\\a", L"..\\c", 0, &a)); P_WSTR("PathAllocCombine value", a); if (a) LocalFree(a); a = NULL; P_HR("PathAllocCanonicalize", PathAllocCanonicalize(L"C:\\a\\.\\b", 0, &a)); P_WSTR("PathAllocCanonicalize value", a); if (a) LocalFree(a);
}

static void t_shlwapi(void) {
    static const char *const v[] = { "C:\\dir\\file.tar.gz", "file", "C:\\", "C:", "\\\\srv\\share\\x.y", "dir\\", "a b.c", "", "\\", "C:\\d.e\\f", "..\\x.exe", "\"C:\\a b\\c.exe\" -x \"1 2\"", "C:/a/b.c", "http://a/b.c" }; char o[MAX_PATH]; enter("vpf_shl");
    for (int i = 0; i < 14; i++) {
        printf("PathFindFileName %d = %d\n", i, (int)(PathFindFileNameA(v[i]) - v[i])); printf("PathFindExtension %d = %d\n", i, (int)(PathFindExtensionA(v[i]) - v[i])); P_NUM(nm("PathIsRelative %d", i), PathIsRelativeA(v[i])); P_NUM(nm("PathIsRoot %d", i), PathIsRootA(v[i])); P_NUM(nm("PathIsUNC %d", i), PathIsUNCA(v[i])); P_NUM(nm("PathGetDriveNumber %d", i), PathGetDriveNumberA(v[i])); P_NUM(nm("PathIsFileSpec %d", i), PathIsFileSpecA(v[i])); P_NUM(nm("PathIsURL %d", i), PathIsURLA(v[i])); { LPSTR g = PathGetArgsA(v[i]); P_STR(nm("PathGetArgs %d", i), g); }
        strcpy(o, v[i]); P_NUM(nm("PathRemoveFileSpec %d", i), PathRemoveFileSpecA(o)); P_STR(nm("PathRemoveFileSpec %d value", i), o); strcpy(o, v[i]); PathStripPathA(o); P_STR(nm("PathStripPath %d", i), o); strcpy(o, v[i]); PathRemoveExtensionA(o); P_STR(nm("PathRemoveExtension %d", i), o); strcpy(o, v[i]); P_NUM(nm("PathRenameExtension %d", i), PathRenameExtensionA(o, ".zip")); P_STR(nm("PathRenameExtension %d value", i), o); strcpy(o, v[i]); PathAddBackslashA(o); P_STR(nm("PathAddBackslash %d", i), o); strcpy(o, v[i]); PathRemoveBackslashA(o); P_STR(nm("PathRemoveBackslash %d", i), o); strcpy(o, v[i]); PathQuoteSpacesA(o); P_STR(nm("PathQuoteSpaces %d", i), o); strcpy(o, v[i]); PathUnquoteSpacesA(o); P_STR(nm("PathUnquoteSpaces %d", i), o); strcpy(o, v[i]); PathRemoveArgsA(o); P_STR(nm("PathRemoveArgs %d", i), o); strcpy(o, v[i]); PathStripToRootA(o); P_STR(nm("PathStripToRoot %d", i), o); o[0] = 0; P_NUM(nm("PathCanonicalize %d", i), PathCanonicalizeA(o, v[i])); P_STR(nm("PathCanonicalize %d value", i), o); o[0] = 0; PathCombineA(o, "C:\\base\\dir", v[i]); P_STR(nm("PathCombine %d", i), o);
    }
    static const char *const m[][2] = { { "a.txt", "*.txt" }, { "a.txt", "*.TXT" }, { "a", "*.*" }, { "a.txt", "*.doc;*.txt" }, { "a.txt", "*.doc; *.txt" }, { "abc", "a?c" }, { "ab", "a??" }, { "", "*" }, { "a.b.c", "*.c" }, { "abc", "abc*" } }; for (int i = 0; i < 10; i++) P_NUM(nm("PathMatchSpec %d", i), PathMatchSpecA(m[i][0], m[i][1]));
    static const char *const rel[][2] = { { "C:\\a\\b", "C:\\a\\c\\d" }, { "C:\\a\\b", "C:\\a\\b" }, { "C:\\a", "D:\\a" }, { "C:\\a\\b\\c", "C:\\x" }, { "C:\\a\\b", "C:\\a\\b\\f" } }; for (int i = 0; i < 5; i++) { o[0] = 0; P_NUM(nm("PathRelativePathTo %d", i), PathRelativePathToA(o, rel[i][0], FILE_ATTRIBUTE_DIRECTORY, rel[i][1], 0)); P_STR(nm("PathRelativePathTo %d value", i), o); o[0] = 0; P_NUM(nm("PathCommonPrefix %d", i), PathCommonPrefixA(rel[i][0], rel[i][1], o)); P_STR(nm("PathCommonPrefix %d value", i), o); P_NUM(nm("PathIsPrefix %d", i), PathIsPrefixA(rel[i][0], rel[i][1])); P_NUM(nm("PathIsSameRoot %d", i), PathIsSameRootA(rel[i][0], rel[i][1])); }
    for (int i = 5; i < 30; i += 6) { o[0] = 0; P_NUM(nm("PathCompactPathEx %d", i), PathCompactPathExA(o, "C:\\some folder\\deeper\\file name.txt", i, 0)); P_STR(nm("PathCompactPathEx %d value", i), o); } strcpy(o, "C:\\WINDOWS\\FILE.TXT"); P_NUM("PathMakePretty", PathMakePrettyA(o)); P_STR("PathMakePretty value", o); DWORD n = MAX_PATH; P_HR("UrlCreateFromPath", UrlCreateFromPathA("C:\\a b\\c#1%.txt", o, &n, 0)); P_STR("url", o); n = MAX_PATH; P_HR("PathCreateFromUrl", PathCreateFromUrlA("file:///C:/a%20b/c.txt", o, &n, 0)); P_STR("path", o);
    put("f", "x"); CreateDirectoryA("d", NULL); B("PathFileExists file", PathFileExistsA("f")); B("PathFileExists directory", PathFileExistsA("d")); B("PathFileExists missing", PathFileExistsA("zz")); B("PathFileExists missing parent", PathFileExistsA("zz\\a")); P_NUM("PathIsDirectory directory", PathIsDirectoryA("d")); P_NUM("PathIsDirectory file", PathIsDirectoryA("f")); P_NUM("PathIsDirectoryEmpty", PathIsDirectoryEmptyA("d")); put("d\\x", ""); P_NUM("PathIsDirectoryEmpty not empty", PathIsDirectoryEmptyA("d")); strcpy(o, "notepad.exe"); B("PathFindOnPath", PathFindOnPathA(o, NULL)); strcpy(o, "vigil_khong_co.exe"); B("PathFindOnPath missing", PathFindOnPathA(o, NULL)); leave();
}

static const struct { GUID g; const char *leaf, *env; } kf[] = {
    { { 0xB4BFCC3A, 0xDB2C, 0x424C, { 0xB0, 0x29, 0x7F, 0xE9, 0x9A, 0x87, 0xC6, 0x41 } }, "Desktop", NULL }, { { 0xFDD39AD0, 0x238F, 0x46AF, { 0xAD, 0xB4, 0x6C, 0x85, 0x48, 0x03, 0x69, 0xC7 } }, "Documents", NULL }, { { 0x374DE290, 0x123F, 0x4565, { 0x91, 0x64, 0x39, 0xC4, 0x92, 0x5E, 0x46, 0x7B } }, "Downloads", NULL }, { { 0x4C5C32FF, 0xBB9D, 0x43B0, { 0xB5, 0xB4, 0x2D, 0x72, 0xE5, 0x4E, 0xAA, 0xA4 } }, "Saved Games", NULL },
    { { 0x3EB685DB, 0x65F9, 0x4CF6, { 0xA0, 0x3A, 0xE3, 0xEF, 0x65, 0x72, 0x9F, 0x3D } }, "Roaming", "APPDATA" }, { { 0xF1B32785, 0x6FBA, 0x4FCF, { 0x9D, 0x55, 0x7B, 0x8E, 0x7F, 0x15, 0x70, 0x91 } }, "Local", "LOCALAPPDATA" }, { { 0xA520A1A4, 0x1780, 0x4FF6, { 0xBD, 0x18, 0x16, 0x73, 0x43, 0xC5, 0xAF, 0x16 } }, "LocalLow", NULL }, { { 0x62AB5D82, 0xFDC1, 0x4DC3, { 0xA9, 0xDD, 0x07, 0x0D, 0x1D, 0x49, 0x5D, 0x97 } }, "ProgramData", "ProgramData" },
    { { 0x905E63B6, 0xC1BF, 0x494E, { 0xB2, 0x9C, 0x65, 0xB7, 0x32, 0xD3, 0xD2, 0x1A } }, NULL, "ProgramFiles" }, { { 0x7C5A40EF, 0xA0FB, 0x4BFC, { 0x87, 0x4A, 0xC0, 0xF2, 0xE0, 0xB9, 0xFA, 0x8E } }, "Program Files (x86)", "ProgramFiles(x86)" }, { { 0x6D809377, 0x6AF0, 0x444B, { 0x89, 0x57, 0xA3, 0x77, 0x3F, 0x02, 0x20, 0x0E } }, "Program Files", "ProgramW6432" }, { { 0xF7F1ED05, 0x9F6D, 0x47A2, { 0xAA, 0xAE, 0x29, 0xD3, 0x17, 0xC6, 0xF0, 0x66 } }, "Common Files", "CommonProgramFiles" },
    { { 0xF38BF404, 0x1D43, 0x42F2, { 0x93, 0x05, 0x67, 0xDE, 0x0B, 0x28, 0xFC, 0x23 } }, "Windows", "windir" }, { { 0x1AC14E77, 0x02E7, 0x4E5D, { 0xB7, 0x44, 0x2E, 0xB1, 0xAE, 0x51, 0x98, 0xB7 } }, "System32", NULL }, { { 0xD65231B0, 0xB2F1, 0x4857, { 0xA4, 0xCE, 0xA8, 0xE7, 0xC6, 0xEA, 0x7D, 0x27 } }, "SysWOW64", NULL }, { { 0xFD228CB7, 0xAE11, 0x4AE3, { 0x86, 0x4C, 0x16, 0xF3, 0x91, 0x0A, 0xB8, 0xFE } }, "Fonts", NULL }, { { 0x5E6C858F, 0x0E22, 0x4760, { 0x9A, 0xFE, 0xEA, 0x33, 0x17, 0xB6, 0x71, 0x73 } }, NULL, "USERPROFILE" }, { { 0xDFDF76A2, 0xC82A, 0x4D63, { 0x90, 0x6A, 0x56, 0x44, 0xAC, 0x45, 0x73, 0x85 } }, "Public", "PUBLIC" }, { { 0xED4824AF, 0xDCE4, 0x45A8, { 0x81, 0xE2, 0xFC, 0x79, 0x65, 0x08, 0x36, 0x34 } }, NULL, NULL }, { { 0x12345678, 1, 2, { 3 } }, NULL, NULL } };
static void t_folders(void) {
    char a[600], b[600];
    for (int i = 0; i < 20; i++) { PWSTR w = NULL; HRESULT r = SHGetKnownFolderPath(&kf[i].g, 0, NULL, &w); P_HR(nm("known folder %d", i), r); a[0] = 0; if (w) WideCharToMultiByte(CP_ACP, 0, w, -1, a, 600, NULL, NULL); CoTaskMemFree(w); if (FAILED(r)) continue; P_NUM(nm("known folder %d exists", i), exists(a)); if (kf[i].leaf) { size_t n = strlen(a), k = strlen(kf[i].leaf); P_NUM(nm("known folder %d leaf %s", i, kf[i].leaf), n > k && !_stricmp(a + n - k, kf[i].leaf)); } if (kf[i].env) { b[0] = 0; GetEnvironmentVariableA(kf[i].env, b, 600); P_NUM(nm("known folder %d equals %s", i, kf[i].env), !_stricmp(a, b)); } }
    static const int cs[] = { CSIDL_PERSONAL, CSIDL_APPDATA, CSIDL_LOCAL_APPDATA, CSIDL_COMMON_APPDATA, CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILES_COMMON, CSIDL_WINDOWS, CSIDL_SYSTEM, CSIDL_PROFILE, CSIDL_DESKTOPDIRECTORY, CSIDL_MYPICTURES, CSIDL_FONTS, CSIDL_STARTUP, CSIDL_PROGRAMS, CSIDL_COMMON_DOCUMENTS, CSIDL_CONTROLS, CSIDL_DRIVES, 0x99 }; for (int i = 0; i < 18; i++) { a[0] = 0; P_HR(nm("SHGetFolderPath %x", cs[i]), SHGetFolderPathA(NULL, cs[i], NULL, SHGFP_TYPE_CURRENT, a)); P_NUM(nm("SHGetFolderPath %x exists", cs[i]), a[0] && exists(a)); }
    UINT n = GetSystemDirectoryA(a, 600); B("GetSystemDirectory", n == strlen(a) && n > 9 && !_stricmp(a + n - 9, "\\system32")); P_NUM("GetSystemDirectory small", GetSystemDirectoryA(b, 3) == n + 1); n = GetWindowsDirectoryA(a, 600); GetEnvironmentVariableA("SystemRoot", b, 600); B("GetWindowsDirectory is SystemRoot", n && !_stricmp(a, b)); n = GetSystemWow64DirectoryA(a, 600); B("GetSystemWow64Directory", n > 9 && !_stricmp(a + n - 9, "\\syswow64")); n = GetSystemWindowsDirectoryA(a, 600); B("GetSystemWindowsDirectory", n && !_stricmp(a, b)); n = GetTempPathA(600, a); B("GetTempPath ends with a separator", n && a[n - 1] == '\\' && exists(a)); P_NUM("GetTempPath small", GetTempPathA(2, b) == n + 1);
    SetEnvironmentVariableA("TMP", "C:\\Windows"); GetTempPathA(600, a); P_STR("GetTempPath follows TMP", a); SetEnvironmentVariableA("TMP", NULL); SetEnvironmentVariableA("TEMP", "C:/x/../Windows/"); GetTempPathA(600, a); P_STR("GetTempPath then TEMP", a);
    static const char *const ev[] = { "ALLUSERSPROFILE", "APPDATA", "CommonProgramFiles", "CommonProgramFiles(x86)", "CommonProgramW6432", "COMPUTERNAME", "ComSpec", "DriverData", "HOMEDRIVE", "HOMEPATH", "LOCALAPPDATA", "NUMBER_OF_PROCESSORS", "OS", "Path", "PATHEXT", "PROCESSOR_ARCHITECTURE", "PROCESSOR_IDENTIFIER", "PROCESSOR_LEVEL", "PROCESSOR_REVISION", "ProgramData", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "PUBLIC", "SystemDrive", "SystemRoot", "USERNAME", "USERPROFILE", "windir" }; for (int i = 0; i < 29; i++) P_NUM(nm("environment %s", ev[i]), GetEnvironmentVariableA(ev[i], b, 600) > 0); GetEnvironmentVariableA("OS", b, 600); P_STR("OS", b); GetEnvironmentVariableA("PROCESSOR_ARCHITECTURE", b, 600); P_STR("PROCESSOR_ARCHITECTURE", b); b[0] = 0; GetEnvironmentVariableA("PROCESSOR_ARCHITEW6432", b, 600); P_STR("PROCESSOR_ARCHITEW6432", b); GetEnvironmentVariableA("ComSpec", b, 600); P_NUM("ComSpec exists", exists(b));
}

PROBE_MAIN({ "full_path", t_full_path }, { "odd_names", t_odd_names }, { "long_paths", t_long_paths }, { "pathcch", t_pathcch }, { "shlwapi", t_shlwapi }, { "folders", t_folders })
