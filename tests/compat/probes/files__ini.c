// Tệp INI: nhiều trò chơi cũ và bộ cài giữ cấu hình bằng các hàm PrivateProfile.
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

static const char ini[] = "; note\r\ntop = outside\r\n[Main]\r\nwidth=1280\r\n  height  =  720  \r\nname = \"quoted text\"\r\nsingle='one'\r\nhex=0x1F\r\nneg=-5\r\njunk=12abc\r\nplus=+7\r\nempty=\r\nnovalue\r\nsemi=a;b\r\nhalf=\"open\r\nwidth=9\r\n;hidden=1\r\n\r\n[ Spaced ]\r\nk=1\r\n[Main]\r\nsecond=2\r\n[Other\r\nx=3\r\n[Last]\r\nz = a = b\r\nnoend=yes";
static void multi(const char *name, DWORD n, const char *b) { char t[400]; int c = 0; for (DWORD i = 0; i < n && c < 390; i++) t[c++] = b[i] ? b[i] : '|'; t[c] = 0; printf("%s = %lu\n", name, n); P_STR(nm("%s text", name), t); }

static void t_read(void) {
    enter("vpf_ini"); put("a.ini", ini); char b[600]; DWORD n; const char *f = ".\\a.ini"; static const char *const k[][2] = { { "Main", "width" }, { "MAIN", "HEIGHT" }, { "Main", "name" }, { "Main", "single" }, { "Main", "hex" }, { "Main", "neg" }, { "Main", "junk" }, { "Main", "plus" }, { "Main", "empty" }, { "Main", "novalue" }, { "Main", "semi" }, { "Main", "half" }, { "Main", ";hidden" }, { "Main", "second" }, { "Spaced", "k" }, { " Spaced ", "k" }, { "Other", "x" }, { "Last", "z" }, { "Last", "noend" }, { "Main", "top" }, { "", "top" }, { "Main ", " width " }, { "zz", "k" } };
    for (int i = 0; i < 23; i++) { n = GetPrivateProfileStringA(k[i][0], k[i][1], "def", b, 600, f); printf("string %d = %lu\n", i, n); P_STR(nm("string %d text", i), b); P_NUM(nm("int %d", i), (int)GetPrivateProfileIntA(k[i][0], k[i][1], -99, f)); }
    n = GetPrivateProfileStringA("Main", "zz", "trail  ", b, 600, f); P_NUM("default is trimmed", n); P_STR("default", b); n = GetPrivateProfileStringA("Main", "zz", NULL, b, 600, f); P_NUM("null default", n); n = GetPrivateProfileStringA("Main", "name", "", b, 5, f); P_NUM("cut", n); P_STR("cut text", b); multi("key names", GetPrivateProfileStringA("Main", NULL, "", b, 600, f), b); multi("key names cut", GetPrivateProfileStringA("Main", NULL, "", b, 12, f), b); multi("section names", GetPrivateProfileStringA(NULL, NULL, "", b, 600, f), b); multi("GetPrivateProfileSectionNames", GetPrivateProfileSectionNamesA(b, 600, f), b); multi("GetPrivateProfileSection", GetPrivateProfileSectionA("Main", b, 600, f), b); multi("GetPrivateProfileSection cut", GetPrivateProfileSectionA("Main", b, 20, f), b); multi("GetPrivateProfileSection missing", GetPrivateProfileSectionA("zz", b, 600, f), b); SetLastError(P_UNSET); n = GetPrivateProfileStringA("a", "b", "gone", b, 600, ".\\zz.ini"); printf("missing file = %lu | %lu\n", n, GetLastError()); P_STR("missing file text", b);
    wchar_t w[200]; HANDLE h = op("u.ini", GENERIC_WRITE, 0, CREATE_ALWAYS, 0); static const wchar_t u[] = L"\ufeff[S]\r\nk=\u1ec7\u3042\r\n"; WriteFile(h, u, sizeof u - 2, &n, NULL); CloseHandle(h); GetPrivateProfileStringW(L"S", L"k", L"?", w, 200, L".\\u.ini"); P_WSTR("utf-16 file", w); put("n.ini", "[A]\nx=1\n[B]\ny=2\n"); P_NUM("line feed only", GetPrivateProfileIntA("B", "y", 0, ".\\n.ini")); put("bom.ini", "\xEF\xBB\xBF[A]\r\nx=5\r\n[B]\r\nx=6\r\n"); P_NUM("utf-8 mark hides the first section", GetPrivateProfileIntA("A", "x", 0, ".\\bom.ini")); P_NUM("second section", GetPrivateProfileIntA("B", "x", 0, ".\\bom.ini")); leave();
}
static void t_write(void) {
    enter("vpf_iniw"); const char *f = ".\\w.ini"; B("new file", WritePrivateProfileStringA("One", "a", "1", f)); slurp("file 1", "w.ini"); WritePrivateProfileStringA("Two", "b", " spaced ", f); WritePrivateProfileStringA("one", "A", "2", f); WritePrivateProfileStringA("One", "c", "\"q\"", f); slurp("file 2", "w.ini"); B("null value removes the key", WritePrivateProfileStringA("One", "a", NULL, f)); B("remove a missing key", WritePrivateProfileStringA("One", "zz", NULL, f)); slurp("file 3", "w.ini"); B("empty value", WritePrivateProfileStringA("One", "e", "", f)); B("null key removes the section", WritePrivateProfileStringA("One", NULL, NULL, f)); slurp("file 4", "w.ini"); B("WritePrivateProfileSection", WritePrivateProfileSectionA("Three", "x=1\0y=2\0", f)); slurp("file 5", "w.ini"); B("replace a section", WritePrivateProfileSectionA("Three", "z=3\0", f)); slurp("file 6", "w.ini"); WritePrivateProfileStringA(NULL, NULL, NULL, f);
    put("k.ini", "; keep\r\n[S]\r\n; inner\r\na = 1 ; tail\r\n\r\n\r\n[T]\r\nb=2"); WritePrivateProfileStringA("S", "a", "9", ".\\k.ini"); WritePrivateProfileStringA("S", "n", "new", ".\\k.ini"); WritePrivateProfileStringA("T", "c", "3", ".\\k.ini"); slurp("comments and blank lines are kept", "k.ini"); B("missing directory", WritePrivateProfileStringA("S", "a", "1", ".\\zz\\k.ini")); SetFileAttributesA("k.ini", FILE_ATTRIBUTE_READONLY); B("readonly file", WritePrivateProfileStringA("S", "a", "1", ".\\k.ini")); struct { int a; char b[4]; } s = { 0x12345678, "xyz" }, r = { 0 }; B("struct", WritePrivateProfileStructA("St", "s", &s, sizeof s, f)); char b[64]; GetPrivateProfileStringA("St", "s", "", b, 64, f); P_STR("struct text", b); B("read struct", GetPrivateProfileStructA("St", "s", &r, sizeof r, f)); P_NUM("struct is the same", !memcmp(&s, &r, sizeof s)); B("read struct of another size", GetPrivateProfileStructA("St", "s", &r, 4, f)); leave();
}
PROBE_MAIN({ "read", t_read }, { "write", t_write })
