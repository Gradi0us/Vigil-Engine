// Kiểm tra bộ nhớ, giờ, biến môi trường, chữ, registry và các hàm hệ thống. Mỗi dòng một phép thử; mã thoát là số phép hỏng.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <objbase.h>
#include <psapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int total, bad;
static void check(int ok, const char *name, int line) {
    DWORD e = GetLastError(); total++;
    if (ok) printf("ok  %s\n", name); else { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); }
}
#define T(name, cond) check(!!(cond), name, __LINE__)
#define FAILS(name, call, err) do { SetLastError(0xdead); int r_ = !!(call); check(!r_ && GetLastError() == (err), name, __LINE__); } while (0)

static void memory(void) {
    MEMORY_BASIC_INFORMATION i; DWORD old; SYSTEM_INFO s; GetSystemInfo(&s);
    T("GetSystemInfo", s.dwPageSize == 4096 && s.dwAllocationGranularity == 65536 && s.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 && s.dwNumberOfProcessors >= 1);
    char *p = VirtualAlloc(NULL, 0x30000, MEM_RESERVE, PAGE_READWRITE); T("giữ chỗ, thẳng hàng 64 KB", p && !((ULONG_PTR)p & 0xffff));
    T("VirtualQuery vùng giữ chỗ", VirtualQuery(p + 0x1234, &i, sizeof i) == 48 && i.State == MEM_RESERVE && i.BaseAddress == p + 0x1000 && i.AllocationBase == p && i.RegionSize == 0x2f000 && i.Type == MEM_PRIVATE);
    T("cấp một trang ở giữa", VirtualAlloc(p + 0x5001, 1, MEM_COMMIT, PAGE_READWRITE) == p + 0x5000 && p[0x5000] == 0); p[0x5000] = 7;
    T("VirtualQuery trang đã cấp", VirtualQuery(p + 0x5000, &i, sizeof i) && i.State == MEM_COMMIT && i.Protect == PAGE_READWRITE && i.RegionSize == 4096);
    T("VirtualProtect", VirtualProtect(p + 0x5000, 4096, PAGE_READONLY, &old) && old == PAGE_READWRITE && VirtualQuery(p + 0x5000, &i, sizeof i) && i.Protect == PAGE_READONLY && p[0x5000] == 7);
    FAILS("VirtualProtect trang chưa cấp", VirtualProtect(p, 4096, PAGE_READONLY, &old), ERROR_INVALID_ADDRESS); FAILS("quyền sai", VirtualAlloc(NULL, 4096, MEM_COMMIT, 0x33), ERROR_INVALID_PARAMETER);
    T("MEM_DECOMMIT", VirtualFree(p + 0x5000, 4096, MEM_DECOMMIT) && VirtualAlloc(p + 0x5000, 4096, MEM_COMMIT, PAGE_READWRITE) && p[0x5000] == 0);
    FAILS("giữ chỗ chồng lên vùng cũ", VirtualAlloc(p, 4096, MEM_RESERVE, PAGE_READWRITE), ERROR_INVALID_ADDRESS); FAILS("MEM_RELEASE kèm cỡ", VirtualFree(p, 4096, MEM_RELEASE), ERROR_INVALID_PARAMETER);
    T("MEM_RELEASE", VirtualFree(p, 0, MEM_RELEASE) && VirtualQuery(p, &i, sizeof i) && i.State == MEM_FREE); FAILS("MEM_RELEASE lần hai", VirtualFree(p, 0, MEM_RELEASE), ERROR_INVALID_ADDRESS);
    T("VirtualQuery mã của EXE", VirtualQuery((void *)(ULONG_PTR)&memory, &i, sizeof i) && i.Type == MEM_IMAGE && i.AllocationBase == GetModuleHandleW(NULL) && i.Protect == PAGE_EXECUTE_READ);
    T("VirtualQuery ngăn xếp", VirtualQuery(&i, &i, sizeof i) && i.State == MEM_COMMIT && i.Protect == PAGE_READWRITE);

    HANDLE h = HeapCreate(0, 0, 0); char *a = HeapAlloc(h, HEAP_ZERO_MEMORY, 100); T("HeapAlloc", a && !a[99] && !((ULONG_PTR)a & 15) && HeapSize(h, 0, a) == 100); strcpy(a, "heap");
    a = HeapReAlloc(h, HEAP_ZERO_MEMORY, a, 100000); T("HeapReAlloc", a && !strcmp(a, "heap") && !a[99999] && HeapSize(h, 0, a) == 100000); T("HeapFree, HeapDestroy", HeapFree(h, 0, a) && HeapAlloc(h, 0, 10) && HeapDestroy(h));
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 50); char *q = GlobalLock(g); T("GlobalLock", q && !q[49] && GlobalSize(g) >= 50); SetLastError(9); T("GlobalUnlock về 0", !GlobalUnlock(g) && GetLastError() == NO_ERROR); T("GlobalFree", GlobalFree(g) == NULL);
    MEMORYSTATUSEX m = { sizeof m }; T("GlobalMemoryStatusEx", GlobalMemoryStatusEx(&m) && m.ullTotalPhys > m.ullAvailPhys && m.dwMemoryLoad <= 100); m.dwLength = 1; T("GlobalMemoryStatusEx cỡ sai", !GlobalMemoryStatusEx(&m));
    PROCESS_MEMORY_COUNTERS pc; T("GetProcessMemoryInfo", GetProcessMemoryInfo(GetCurrentProcess(), &pc, sizeof pc) && pc.WorkingSetSize > 4096);
}

static void clocks(void) {
    SYSTEMTIME s = { 2024, 2, 0, 29, 13, 5, 9, 250 }, t; FILETIME f; ULARGE_INTEGER u; LARGE_INTEGER a, b, q; char o[64];
    T("SystemTimeToFileTime", SystemTimeToFileTime(&s, &f)); u.LowPart = f.dwLowDateTime; u.HighPart = f.dwHighDateTime; T("giá trị FILETIME", u.QuadPart == 133536855092500000ULL);
    T("FileTimeToSystemTime", FileTimeToSystemTime(&f, &t) && t.wYear == 2024 && t.wMonth == 2 && t.wDay == 29 && t.wDayOfWeek == 4 && t.wHour == 13 && t.wMilliseconds == 250);
    f.dwLowDateTime = f.dwHighDateTime = 0; T("mốc 1601", FileTimeToSystemTime(&f, &t) && t.wYear == 1601 && t.wMonth == 1 && t.wDay == 1 && t.wDayOfWeek == 1); s.wMonth = 13; FAILS("tháng 13", SystemTimeToFileTime(&s, &f), ERROR_INVALID_PARAMETER); s.wMonth = 2;
    T("QueryPerformanceFrequency", QueryPerformanceFrequency(&q) && q.QuadPart >= 1000000); QueryPerformanceCounter(&a); ULONGLONG k = GetTickCount64(); Sleep(30); QueryPerformanceCounter(&b);
    T("đồng hồ chạy", (b.QuadPart - a.QuadPart) * 1000 / q.QuadPart >= 25 && GetTickCount64() - k >= 15 && (b.QuadPart - a.QuadPart) / q.QuadPart < 5); GetSystemTime(&t); T("GetSystemTime", t.wYear >= 2024 && t.wYear < 2100);
    T("GetDateFormatA", GetDateFormatA(LOCALE_INVARIANT, 0, &s, "ddd, dd MMM yyyy 'lúc'", o, 64) && !strncmp(o, "Thu, 29 Feb 2024 ", 17)); T("GetTimeFormatA", GetTimeFormatA(LOCALE_INVARIANT, 0, &s, "hh:mm:ss tt", o, 64) == 12 && !strcmp(o, "01:05:09 PM"));
    TIME_ZONE_INFORMATION z; T("GetTimeZoneInformation", GetTimeZoneInformation(&z) != TIME_ZONE_ID_INVALID && z.Bias >= -14 * 60 && z.Bias <= 14 * 60);
}

static void environment(void) {
    char b[300]; DWORD n; T("SystemRoot", GetEnvironmentVariableA("SYSTEMROOT", b, 300) > 0 && b[1] == ':'); T("PROCESSOR_ARCHITECTURE", GetEnvironmentVariableA("PROCESSOR_ARCHITECTURE", b, 300) == 5 && !strcmp(b, "AMD64"));
    FAILS("biến không có", GetEnvironmentVariableA("VIGIL_KHONG", b, 300), ERROR_ENVVAR_NOT_FOUND); T("đặt và đọc biến", SetEnvironmentVariableW(L"VigilThu", L"được") && GetEnvironmentVariableA("VIGILTHU", b, 300) > 0);
    SetEnvironmentVariableA("VT2", "12345"); T("vùng đệm thiếu", GetEnvironmentVariableA("VT2", b, 5) == 6); T("vừa đủ", GetEnvironmentVariableA("VT2", b, 6) == 5 && !strcmp(b, "12345"));
    n = ExpandEnvironmentStringsA("[%VT2%] %VIGIL_KHONG% 5%", b, 300); T("ExpandEnvironmentStrings", !strcmp(b, "[12345] %VIGIL_KHONG% 5%") && n >= strlen(b) + 1);
    WCHAR *e = GetEnvironmentStringsW(), *p = e; int hit = 0; for (; *p; p += lstrlenW(p) + 1) if (!lstrcmpW(p, L"VT2=12345")) hit = 1; T("GetEnvironmentStringsW", hit && FreeEnvironmentStringsW(e));
    T("xóa biến", SetEnvironmentVariableA("VT2", NULL) && !GetEnvironmentVariableA("VT2", b, 300)); T("GetCommandLine", GetCommandLineA()[0] && lstrlenW(GetCommandLineW()) > 0);
    int argc; WCHAR **v = CommandLineToArgvW(L"\"C:\\a b\\x.exe\" mot \"hai ba\" c\\\\\\\"d e\\\\", &argc); T("CommandLineToArgvW", argc == 5 && !lstrcmpW(v[0], L"C:\\a b\\x.exe") && !lstrcmpW(v[2], L"hai ba") && !lstrcmpW(v[3], L"c\\\"d") && !lstrcmpW(v[4], L"e\\\\")); LocalFree(v);
    STARTUPINFOW s; GetStartupInfoW(&s); T("GetStartupInfoW", s.cb == sizeof s); OSVERSIONINFOEXW o = { sizeof o }; o.dwMajorVersion = 6; o.dwMinorVersion = 1;
    DWORDLONG m = VerSetConditionMask(VerSetConditionMask(0, VER_MAJORVERSION, VER_GREATER_EQUAL), VER_MINORVERSION, VER_GREATER_EQUAL); T("VerifyVersionInfo từ Windows 7", VerifyVersionInfoW(&o, VER_MAJORVERSION | VER_MINORVERSION, m));
    o.dwMajorVersion = 99; FAILS("VerifyVersionInfo bản 99", VerifyVersionInfoW(&o, VER_MAJORVERSION | VER_MINORVERSION, m), ERROR_OLD_WIN_VERSION);
}

static DWORD fmt(DWORD fl, const void *src, DWORD id, char *o, DWORD n, ...) { va_list a; va_start(a, n); DWORD r = FormatMessageA(fl, src, id, 0, o, n, &a); va_end(a); return r; }
static void text(void) {
    WCHAR w[64]; char a[64]; BOOL used = 7; const WCHAR viet[] = { 0x1EC6, 'x', 0xD83D, 0xDE00, 0 };
    T("MultiByteToWideChar hỏi cỡ", MultiByteToWideChar(CP_UTF8, 0, "Vi\xE1\xBB\x87t", -1, NULL, 0) == 5); T("MultiByteToWideChar", MultiByteToWideChar(CP_UTF8, 0, "Vi\xE1\xBB\x87t", 6, w, 64) == 4 && w[2] == 0x1EC7);
    FAILS("UTF-8 hỏng với MB_ERR_INVALID_CHARS", MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, "a\xFF", 2, w, 64), ERROR_NO_UNICODE_TRANSLATION); T("UTF-8 hỏng thành U+FFFD", MultiByteToWideChar(CP_UTF8, 0, "a\xFF", 2, w, 64) == 2 && w[1] == 0xFFFD);
    FAILS("vùng đệm nhỏ", MultiByteToWideChar(CP_UTF8, 0, "abcdef", -1, w, 3), ERROR_INSUFFICIENT_BUFFER); FAILS("độ dài 0", MultiByteToWideChar(CP_UTF8, 0, "", 0, w, 3), ERROR_INVALID_PARAMETER);
    T("WideCharToMultiByte", WideCharToMultiByte(CP_UTF8, 0, viet, -1, a, 64, NULL, NULL) == 9 && !memcmp(a, "\xE1\xBB\x86x\xF0\x9F\x98\x80", 9)); T("mã 1252, ký tự thay thế", WideCharToMultiByte(1252, 0, L"\x20AC\x1EC7", 2, a, 64, "#", &used) == 2 && (BYTE)a[0] == 0x80 && a[1] == '#' && used);
    T("LCMapStringW chữ hoa", LCMapStringW(LOCALE_INVARIANT, LCMAP_UPPERCASE, L"\x1EC7\xE9z1", 4, w, 64) == 4 && w[0] == 0x1EC6 && w[1] == 0xC9 && w[2] == 'Z'); T("LCMapStringEx chữ thường", LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, L"AB\x0110", -1, w, 64, NULL, NULL, 0) == 4 && w[2] == 0x111 && !w[3]);
    WORD ty[4]; T("GetStringTypeW", GetStringTypeW(CT_CTYPE1, L"A1 z", 4, ty) && (ty[0] & (C1_UPPER | C1_XDIGIT | C1_ALPHA)) == (C1_UPPER | C1_XDIGIT | C1_ALPHA) && ty[1] & C1_DIGIT && ty[2] & C1_SPACE && ty[2] & C1_BLANK && ty[3] & C1_LOWER && !(ty[3] & C1_XDIGIT));
    T("CompareStringW", CompareStringW(LOCALE_INVARIANT, 0, L"abc", -1, L"abd", -1) == CSTR_LESS_THAN && CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE, L"ABC", -1, L"abc", -1) == CSTR_EQUAL && CompareStringW(LOCALE_INVARIANT, 0, L"b", -1, L"A", -1) == CSTR_GREATER_THAN);
    T("lstrcmp: chữ thường đứng trước", lstrcmpA("a", "A") < 0 && lstrcmpA("A", "b") < 0 && lstrcmpiA("vigil", "VIGIL") == 0); T("CompareStringOrdinal", CompareStringOrdinal(L"a", 1, L"B", 1, FALSE) == CSTR_GREATER_THAN && CompareStringOrdinal(L"a", 1, L"B", 1, TRUE) == CSTR_LESS_THAN);
    T("lstrcpyn", lstrcpynA(a, "abcdef", 4) == a && !strcmp(a, "abc")); CPINFO ci; T("GetCPInfo", GetCPInfo(CP_UTF8, &ci) && ci.MaxCharSize == 4 && IsValidCodePage(65001) && IsValidCodePage(1252) && !IsValidCodePage(12345));
    T("GetLocaleInfoEx", GetLocaleInfoEx(LOCALE_NAME_INVARIANT, LOCALE_SDECIMAL, w, 64) == 2 && w[0] == '.' && GetUserDefaultLocaleName(w, 64) > 2);
    T("FormatMessage hệ thống", FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, 2, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), a, 64, NULL) == 0 || a[strlen(a) - 1] == '\n');
    char *s = NULL; T("FormatMessage tự cấp", FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, 5, 0, (char *)&s, 0, NULL) > 5 && s); LocalFree(s);
    T("FormatMessage chèn tham số", fmt(FORMAT_MESSAGE_FROM_STRING, "%2!s! %1!04d! %%%n", 0, a, 64, 42, "xin") == 12 && !strcmp(a, "xin 0042 %\r\n"));
    FAILS("FormatMessage mã lạ", FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, NULL, 0x2FFFFFF1, 0, a, 64, NULL), ERROR_MR_MID_NOT_FOUND); T("MulDiv làm tròn", MulDiv(7, 3, 2) == 11 && MulDiv(-7, 3, 2) == -11 && MulDiv(1, 1, 0) == -1);
    void *p = EncodePointer((void *)&text); T("EncodePointer", DecodePointer(p) == (void *)&text);
}

static void registry(void) {
    HKEY k, s; DWORD disp, ty, n, v = 0; char b[64]; WCHAR w[64]; const char *path = "Software\\VigilThu";
    T("RegCreateKeyEx", RegCreateKeyExA(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &disp) == 0 && disp == REG_CREATED_NEW_KEY); T("mở lại khóa", RegCreateKeyExA(HKEY_CURRENT_USER, "SOFTWARE\\vigilthu", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, &disp) == 0 && disp == REG_OPENED_EXISTING_KEY); RegCloseKey(s);
    v = 77; T("RegSetValueEx", RegSetValueExA(k, "So", 0, REG_DWORD, (BYTE *)&v, 4) == 0 && RegSetValueExA(k, "Chu", 0, REG_SZ, (BYTE *)"xin chao", 9) == 0 && RegSetValueExW(k, NULL, 0, REG_SZ, (BYTE *)L"mac dinh", 18) == 0);
    v = 0; n = 4; T("RegQueryValueEx DWORD", RegQueryValueExW(k, L"SO", NULL, &ty, (BYTE *)&v, &n) == 0 && ty == REG_DWORD && v == 77 && n == 4); n = 64; T("chữ A đọc bằng W", RegQueryValueExW(k, L"Chu", NULL, &ty, (BYTE *)w, &n) == 0 && ty == REG_SZ && n == 18 && !lstrcmpW(w, L"xin chao"));
    n = 3; T("thiếu chỗ", RegQueryValueExA(k, "Chu", NULL, NULL, (BYTE *)b, &n) == ERROR_MORE_DATA && n == 9); T("giá trị không có", RegQueryValueExA(k, "x", NULL, NULL, NULL, &n) == ERROR_FILE_NOT_FOUND);
    n = 64; T("RegGetValue", RegGetValueA(HKEY_CURRENT_USER, path, "Chu", RRF_RT_REG_SZ, NULL, b, &n) == 0 && !strcmp(b, "xin chao")); n = 64; T("RegGetValue sai kiểu", RegGetValueA(HKEY_CURRENT_USER, path, "Chu", RRF_RT_REG_DWORD, NULL, b, &n) == ERROR_UNSUPPORTED_TYPE);
    RegCreateKeyExA(k, "b", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, NULL); RegCloseKey(s); RegCreateKeyExA(k, "a\\c", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &s, NULL); RegCloseKey(s);
    int c = 0; for (n = 64; RegEnumKeyExA(k, (DWORD)c, b, &n, NULL, NULL, NULL, NULL) == 0; n = 64) c++; T("RegEnumKeyEx", c == 2); n = 64; T("hết khóa con", RegEnumKeyExA(k, 2, b, &n, NULL, NULL, NULL, NULL) == ERROR_NO_MORE_ITEMS);
    DWORD vals = 0, keys = 0; T("RegQueryInfoKey", RegQueryInfoKeyA(k, NULL, NULL, NULL, &keys, NULL, NULL, &vals, NULL, NULL, NULL, NULL) == 0 && keys == 2 && vals == 3); T("RegDeleteValue", RegDeleteValueA(k, "So") == 0 && RegDeleteValueA(k, "So") == ERROR_FILE_NOT_FOUND);
    T("RegDeleteKey còn con", RegDeleteKeyA(k, "a") == ERROR_ACCESS_DENIED); RegCloseKey(k); T("RegDeleteTree", RegDeleteTreeA(HKEY_CURRENT_USER, path) == 0 && RegOpenKeyExA(HKEY_CURRENT_USER, path, 0, KEY_READ, &k) == ERROR_FILE_NOT_FOUND);
    n = 64; T("ProductName", RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductName", RRF_RT_REG_SZ, NULL, b, &n) == 0 && !strncmp(b, "Windows", 7)); T("RegOpenKeyEx không có", RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\VigilKhong", 0, KEY_READ, &k) == ERROR_FILE_NOT_FOUND);
}

static void others(void) {
    char a[MAX_PATH]; WCHAR w[64], *k; GUID g, h; BYTE r[32] = { 0 }; int z = 0; HCRYPTPROV cp;
    T("SHGetFolderPath", SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, a) == S_OK && PathIsDirectoryA(a)); T("SHGetKnownFolderPath", SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &k) == S_OK && PathFileExistsW(k)); CoTaskMemFree(k);
    T("CoInitializeEx", CoInitializeEx(NULL, COINIT_MULTITHREADED) == S_OK && CoInitializeEx(NULL, COINIT_MULTITHREADED) == S_FALSE); CoUninitialize(); CoUninitialize(); T("CoCreateGuid", CoCreateGuid(&g) == S_OK && (g.Data3 >> 12) == 4);
    T("GUID đổi qua chữ và ngược lại", StringFromGUID2(&g, w, 64) == 39 && CLSIDFromString(w, &h) == S_OK && IsEqualGUID(&g, &h)); T("CryptGenRandom", CryptAcquireContextA(&cp, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) && CryptGenRandom(cp, 32, r)); for (int i = 0; i < 32; i++) z += !r[i]; T("số ngẫu nhiên khác 0", z < 16); CryptReleaseContext(cp, 0);
    T("PathFindFileName", !strcmp(PathFindFileNameA("C:\\a\\b.txt"), "b.txt") && !strcmp(PathFindExtensionA("C:\\a.x\\b"), "") && !strcmp(PathFindExtensionA("b.tar.gz"), ".gz")); T("PathCombine", PathCombineA(a, "C:\\a\\b", "..\\c.txt") && !strcmp(a, "C:\\a\\c.txt")); T("PathRemoveFileSpec", PathRemoveFileSpecA(a) && !strcmp(a, "C:\\a"));
    T("PathMatchSpec", PathMatchSpecA("anh.PNG", "*.png") && !PathMatchSpecA("anh.jpg", "*.png")); T("StrStrI", !lstrcmpW(StrStrIW(L"Vigil Engine", L"ENG"), L"Engine"));
    FARPROC f = GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion"); OSVERSIONINFOW o = { sizeof o }; T("RtlGetVersion", f && ((LONG(WINAPI *)(OSVERSIONINFOW *))(void *)f)(&o) == 0 && o.dwMajorVersion >= 6 && o.dwPlatformId == 2);
    DWORD code, n = 64; T("GetExitCodeProcess", GetExitCodeProcess(GetCurrentProcess(), &code) && code == STILL_ACTIVE); T("GetComputerNameA", GetComputerNameA(a, &n) && n == strlen(a)); n = 64; T("GetUserNameA", GetUserNameA(a, &n) && n == strlen(a) + 1);
    HANDLE io = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1); ULONG_PTR key; OVERLAPPED *ov; T("cổng hoàn tất", io && PostQueuedCompletionStatus(io, 5, 6, NULL) && GetQueuedCompletionStatus(io, &n, &key, &ov, 0) && n == 5 && key == 6); FAILS("cổng hoàn tất hết giờ", GetQueuedCompletionStatus(io, &n, &key, &ov, 10), WAIT_TIMEOUT); CloseHandle(io);
    FAILS("đóng handle sai", CloseHandle((HANDLE)(ULONG_PTR)0x7ffff0), ERROR_INVALID_HANDLE); HMODULE m[8]; T("EnumProcessModules: EXE đứng đầu", EnumProcessModules(GetCurrentProcess(), m, sizeof m, &n) && n >= sizeof *m && m[0] == GetModuleHandleA(NULL));
}

int main(void) {
    memory(); clocks(); environment(); text(); registry(); others();
    printf("sys: %d phép thử, %d sai\n", total, bad); return bad;
}
