// Kiểm tra bộ nhớ, giờ, biến môi trường, chữ, registry và các hàm hệ thống. Mỗi dòng một phép thử; mã thoát là số phép hỏng.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <objbase.h>
#include <psapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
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
    { // cách hỏi số nhân của game mới: phải khớp với GetSystemInfo
        BYTE cs[64 * 32]; ULONG need = 0; BOOL (WINAPI *get)(void *, ULONG, ULONG *, HANDLE, ULONG) = (void *)GetProcAddress(GetModuleHandleA("kernel32"), "GetSystemCpuSetInformation");
        BOOL r = get(NULL, 0, &need, GetCurrentProcess(), 0); DWORD e = GetLastError(); T("GetSystemCpuSetInformation: hỏi cỡ", !r && e == ERROR_INSUFFICIENT_BUFFER && need == s.dwNumberOfProcessors * 32);
        T("GetSystemCpuSetInformation: đủ nhân", get(cs, sizeof cs, &need, GetCurrentProcess(), 0)); DWORD cores = 0; for (ULONG at = 0; at < need; at += *(DWORD *)(cs + at)) cores += *(DWORD *)(cs + at) == 32 && !*(DWORD *)(cs + at + 4) && cs[at + 14] == cores && cs[at + 15] == cores;
        T("GetSystemCpuSetInformation: mỗi nhân một dòng", cores == s.dwNumberOfProcessors);
    }
    T("GetSystemInfo", s.dwPageSize == 4096 && s.dwAllocationGranularity == 65536 && s.wProcessorArchitecture == (sizeof(void *) == 4 ? PROCESSOR_ARCHITECTURE_INTEL : PROCESSOR_ARCHITECTURE_AMD64) && s.dwNumberOfProcessors >= 1);
    char *p = VirtualAlloc(NULL, 0x30000, MEM_RESERVE, PAGE_READWRITE); T("giữ chỗ, thẳng hàng 64 KB", p && !((ULONG_PTR)p & 0xffff));
    T("VirtualQuery vùng giữ chỗ", VirtualQuery(p + 0x1234, &i, sizeof i) == sizeof i && i.State == MEM_RESERVE && i.BaseAddress == p + 0x1000 && i.AllocationBase == p && i.RegionSize == 0x2f000 && i.Type == MEM_PRIVATE);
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
    MEMORYSTATUSEX m = { .dwLength = sizeof m }; T("GlobalMemoryStatusEx", GlobalMemoryStatusEx(&m) && m.ullTotalPhys > m.ullAvailPhys && m.dwMemoryLoad <= 100); m.dwLength = 1; T("GlobalMemoryStatusEx cỡ sai", !GlobalMemoryStatusEx(&m));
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
    char b[300]; DWORD n; T("SystemRoot", GetEnvironmentVariableA("SYSTEMROOT", b, 300) > 0 && b[1] == ':'); T("PROCESSOR_ARCHITECTURE", GetEnvironmentVariableA("PROCESSOR_ARCHITECTURE", b, 300) && !strcmp(b, sizeof(void *) == 8 ? "AMD64" : "x86"));
    FAILS("biến không có", GetEnvironmentVariableA("VIGIL_KHONG", b, 300), ERROR_ENVVAR_NOT_FOUND); T("đặt và đọc biến", SetEnvironmentVariableW(L"VigilThu", L"được") && GetEnvironmentVariableA("VIGILTHU", b, 300) > 0);
    SetEnvironmentVariableA("VT2", "12345"); T("vùng đệm thiếu", GetEnvironmentVariableA("VT2", b, 5) == 6); T("vừa đủ", GetEnvironmentVariableA("VT2", b, 6) == 5 && !strcmp(b, "12345"));
    n = ExpandEnvironmentStringsA("[%VT2%] %VIGIL_KHONG% 5%", b, 300); T("ExpandEnvironmentStrings", !strcmp(b, "[12345] %VIGIL_KHONG% 5%") && n >= strlen(b) + 1);
    WCHAR *e = GetEnvironmentStringsW(), *p = e; int hit = 0; for (; *p; p += lstrlenW(p) + 1) if (!lstrcmpW(p, L"VT2=12345")) hit = 1; T("GetEnvironmentStringsW", hit && FreeEnvironmentStringsW(e));
    T("xóa biến", SetEnvironmentVariableA("VT2", NULL) && !GetEnvironmentVariableA("VT2", b, 300)); T("GetCommandLine", GetCommandLineA()[0] && lstrlenW(GetCommandLineW()) > 0);
    int argc; WCHAR **v = CommandLineToArgvW(L"\"C:\\a b\\x.exe\" mot \"hai ba\" c\\\\\\\"d e\\\\", &argc); T("CommandLineToArgvW", argc == 5 && !lstrcmpW(v[0], L"C:\\a b\\x.exe") && !lstrcmpW(v[2], L"hai ba") && !lstrcmpW(v[3], L"c\\\"d") && !lstrcmpW(v[4], L"e\\\\")); LocalFree(v);
    STARTUPINFOW s; GetStartupInfoW(&s); T("GetStartupInfoW", s.cb == sizeof s); OSVERSIONINFOEXW o = { .dwOSVersionInfoSize = sizeof o }; o.dwMajorVersion = 6; o.dwMinorVersion = 1;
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
    ULONG_PTR inserts[] = { 42, (ULONG_PTR)L"xin" };
    T("FormatMessageW mảng tham số", FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY,
        L"%2!s! %1!04d!", 0, 0, w, 64, (va_list *)inserts) == 8 && !wcscmp(w, L"xin 0042"));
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

static void registry2(void) {
    HKEY k, j; char b[128]; DWORD n, v = 7, d, t; const char *root = "Software\\VigilThu2"; RegDeleteTreeA(HKEY_CURRENT_USER, root); RegDeleteKeyA(HKEY_CURRENT_USER, root);
    RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\VigilThu2\\a\\b", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &d); T("khóa mới", d == REG_CREATED_NEW_KEY); RegSetValueExA(k, "x", 0, REG_DWORD, (BYTE *)&v, 4); RegSetValueExA(k, "chu", 0, REG_SZ, (BYTE *)"abc", 2); RegCloseKey(k);
    RegOpenKeyExA(HKEY_CURRENT_USER, root, 0, KEY_ALL_ACCESS, &k); n = sizeof b; T("RegGetValue tự thêm số 0", RegGetValueA(k, "a\\b", "chu", RRF_RT_REG_SZ, &t, b, &n) == 0 && !strcmp(b, "ab") && n == 3 && t == REG_SZ);
    HANDLE e = CreateEventA(NULL, TRUE, FALSE, NULL); T("RegNotifyChangeKeyValue", RegNotifyChangeKeyValue(k, TRUE, REG_NOTIFY_CHANGE_LAST_SET | REG_NOTIFY_CHANGE_NAME, e, TRUE) == 0 && WaitForSingleObject(e, 0) == WAIT_TIMEOUT); v = 8; RegSetKeyValueA(k, "a\\b", "x", REG_DWORD, &v, 4); T("thay đổi ở khóa con thì báo", WaitForSingleObject(e, 1000) == 0); ResetEvent(e); RegSetKeyValueA(k, "a", "y", REG_DWORD, &v, 4); T("chỉ báo một lần", WaitForSingleObject(e, 30) == WAIT_TIMEOUT); CloseHandle(e);
    RegCreateKeyA(k, "ban sao", &j); T("RegCopyTree", RegCopyTreeA(k, "a", j) == 0 && RegGetValueA(j, "b", "x", RRF_RT_DWORD, NULL, &d, (n = 4, &n)) == 0 && d == 8); RegCloseKey(j); T("RegRenameKey", RegRenameKey(k, L"ban sao", L"ten moi") == 0 && RegOpenKeyA(k, "TEN MOI\\b", &j) == 0 && RegCloseKey(j) == 0 && RegOpenKeyA(k, "ban sao", &j) == ERROR_FILE_NOT_FOUND);
    RegSetKeyValueA(HKEY_LOCAL_MACHINE, "Software\\Classes\\VigilThu.1", NULL, REG_SZ, "may", 4); RegSetKeyValueA(HKEY_CURRENT_USER, "Software\\Classes\\VigilThu.1", NULL, REG_SZ, "nguoi", 6); n = sizeof b; T("HKCR: nhánh của người dùng thắng", RegGetValueA(HKEY_CLASSES_ROOT, "VigilThu.1", NULL, RRF_RT_REG_SZ, NULL, b, &n) == 0 && !strcmp(b, "nguoi")); RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\Classes\\VigilThu.1"); n = sizeof b; T("HKCR: còn lại nhánh của máy", RegGetValueA(HKEY_CLASSES_ROOT, "VigilThu.1", NULL, RRF_RT_REG_SZ, NULL, b, &n) == 0 && !strcmp(b, "may")); RegDeleteKeyA(HKEY_LOCAL_MACHINE, "Software\\Classes\\VigilThu.1");
    T("khung nhìn 32 bit", RegCreateKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\VigilThu32", 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_32KEY, NULL, &j, NULL) == 0 && RegCloseKey(j) == 0 && RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\VigilThu32", 0, KEY_READ | KEY_WOW64_64KEY, &j) == ERROR_FILE_NOT_FOUND && RegOpenKeyA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\VigilThu32", &j) == 0 && RegCloseKey(j) == 0 && RegDeleteKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\VigilThu32", KEY_WOW64_32KEY, 0) == 0);
    n = sizeof b; T("khóa mặc định cho game", RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "~MHz", RRF_RT_DWORD, NULL, &d, (n = 4, &n)) == 0 && d > 1000 && RegOpenKeyA(HKEY_LOCAL_MACHINE, "SYSTEM\\ControlSet001\\Control\\GraphicsDrivers", &j) == 0 && RegCloseKey(j) == 0 && RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", RRF_RT_REG_SZ, NULL, b, (n = sizeof b, &n)) == 0 && n == 37);
    RegCloseKey(k); T("xóa cả cây", RegDeleteTreeA(HKEY_CURRENT_USER, root) == 0 && RegOpenKeyA(HKEY_CURRENT_USER, root, &k) == ERROR_FILE_NOT_FOUND);
}

static void others(void) {
    char a[MAX_PATH]; WCHAR w[64], *k; GUID g, h; BYTE r[32] = { 0 }; int z = 0; HCRYPTPROV cp;
    T("SHGetFolderPath", SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, a) == S_OK && PathIsDirectoryA(a)); T("SHGetKnownFolderPath", SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &k) == S_OK && PathFileExistsW(k)); CoTaskMemFree(k);
    T("CoInitializeEx", CoInitializeEx(NULL, COINIT_MULTITHREADED) == S_OK && CoInitializeEx(NULL, COINIT_MULTITHREADED) == S_FALSE); CoUninitialize(); CoUninitialize(); T("CoCreateGuid", CoCreateGuid(&g) == S_OK && (g.Data3 >> 12) == 4);
    T("GUID đổi qua chữ và ngược lại", StringFromGUID2(&g, w, 64) == 39 && CLSIDFromString(w, &h) == S_OK && IsEqualGUID(&g, &h)); T("CryptGenRandom", CryptAcquireContextA(&cp, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT) && CryptGenRandom(cp, 32, r)); for (int i = 0; i < 32; i++) z += !r[i]; T("số ngẫu nhiên khác 0", z < 16); CryptReleaseContext(cp, 0);
    T("PathFindFileName", !strcmp(PathFindFileNameA("C:\\a\\b.txt"), "b.txt") && !strcmp(PathFindExtensionA("C:\\a.x\\b"), "") && !strcmp(PathFindExtensionA("b.tar.gz"), ".gz")); T("PathCombine", PathCombineA(a, "C:\\a\\b", "..\\c.txt") && !strcmp(a, "C:\\a\\c.txt")); T("PathRemoveFileSpec", PathRemoveFileSpecA(a) && !strcmp(a, "C:\\a"));
    T("PathMatchSpec", PathMatchSpecA("anh.PNG", "*.png") && !PathMatchSpecA("anh.jpg", "*.png")); T("StrStrI", !lstrcmpW(StrStrIW(L"Vigil Engine", L"ENG"), L"Engine"));
    FARPROC f = GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion"); OSVERSIONINFOW o = { .dwOSVersionInfoSize = sizeof o }; T("RtlGetVersion", f && ((LONG(WINAPI *)(OSVERSIONINFOW *))(void *)f)(&o) == 0 && o.dwMajorVersion >= 6 && o.dwPlatformId == 2);
    DWORD code, n = 64; T("GetExitCodeProcess", GetExitCodeProcess(GetCurrentProcess(), &code) && code == STILL_ACTIVE); T("GetComputerNameA", GetComputerNameA(a, &n) && n == strlen(a)); n = 64; T("GetUserNameA", GetUserNameA(a, &n) && n == strlen(a) + 1);
    HANDLE io = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1); ULONG_PTR key; OVERLAPPED *ov; T("cổng hoàn tất", io && PostQueuedCompletionStatus(io, 5, 6, NULL) && GetQueuedCompletionStatus(io, &n, &key, &ov, 0) && n == 5 && key == 6); FAILS("cổng hoàn tất hết giờ", GetQueuedCompletionStatus(io, &n, &key, &ov, 10), WAIT_TIMEOUT); CloseHandle(io);
    FAILS("đóng handle sai", CloseHandle((HANDLE)(ULONG_PTR)0x7ffff0), ERROR_INVALID_HANDLE); HMODULE m[8]; T("EnumProcessModules: EXE đứng đầu", EnumProcessModules(GetCurrentProcess(), m, sizeof m, &n) && n >= sizeof *m && m[0] == GetModuleHandleA(NULL));
}

#ifndef _WIN64
static void invalid_import(DWORD image_size, DWORD at, DWORD bytes, const char *label) {
    char dir[MAX_PATH], path[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH,dir);
    if (!len || len >= MAX_PATH || !GetTempFileNameA(dir,"pe3",0,path)) {
        T("tạo tệp thử PE32",0);
        return;
    }
    BYTE data[512] = {0};
    IMAGE_DOS_HEADER dos = {0};
    IMAGE_NT_HEADERS32 nt = {0};
    dos.e_magic = IMAGE_DOS_SIGNATURE;
    dos.e_lfanew = 64;
    nt.Signature = IMAGE_NT_SIGNATURE;
    nt.FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    nt.FileHeader.Characteristics = IMAGE_FILE_DLL | IMAGE_FILE_EXECUTABLE_IMAGE;
    nt.FileHeader.SizeOfOptionalHeader = sizeof nt.OptionalHeader;
    nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt.OptionalHeader.SizeOfHeaders = sizeof data;
    nt.OptionalHeader.SizeOfImage = image_size;
    nt.OptionalHeader.ImageBase = 0x61000000;
    nt.OptionalHeader.NumberOfRvaAndSizes = 16;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = at;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = bytes;
    memcpy(data,&dos,sizeof dos);
    memcpy(data+64,&nt,sizeof nt);
    FILE *file = fopen(path,"wb");
    int wrote = file && fwrite(data,1,sizeof data,file) == sizeof data;
    if (file && fclose(file)) wrote = 0;
    T("ghi PE32 thử",wrote);
    if (wrote) {
        HMODULE dll = LoadLibraryA(path);
        T(label,!dll && GetLastError() == ERROR_BAD_EXE_FORMAT);
        if (dll) FreeLibrary(dll);
    }
    DeleteFileA(path);
}
static void loader(void) {
    invalid_import(65536, 384, sizeof(IMAGE_IMPORT_DESCRIPTOR)-1, "từ chối bảng import thiếu byte");
    invalid_import(4096, 4096, sizeof(IMAGE_IMPORT_DESCRIPTOR), "từ chối bảng import ngoài SizeOfImage");
    HMODULE m = LoadLibraryA("w32_b.dll");
    T("nạp PE32",m != NULL);
    if (!m) return;
    int (__stdcall *add)(int,int) = (void *)GetProcAddress(m,"add@8");
    if (!add) add = (void *)GetProcAddress(m,"add");
    T("hàm stdcall của DLL x86",add && add(6,7) == 16);
    T("gỡ PE32",FreeLibrary(m));
}
#else
// ---- bộ nạp: DLL dựng bằng tay, ghi ra đĩa rồi nạp ----
static BYTE dll[0x3000]; static DWORD dll_at; // tệp: header 0x400, rồi một section duy nhất ở RVA 0x1000
#define RVA(off) ((off) - 0x400 + 0x1000)
static DWORD put(const void *p, DWORD n, DWORD al) { dll_at = (dll_at + al - 1) & ~(al - 1); DWORD at = dll_at; if (p) memcpy(dll + at, p, n); dll_at += n; return at; }
static DWORD puts_(const char *s) { return put(s, (DWORD)strlen(s) + 1, 1); }
static void w4(DWORD at, DWORD v) { memcpy(dll + at, &v, 4); }
static void w8(DWORD at, ULONGLONG v) { memcpy(dll + at, &v, 8); }
// Xuất: Mot trả 1111, Chuyen chuyển tiếp sang KERNEL32.GetTickCount, số 7 trả 7777, Dem trả số lần DllMain được gọi, BiNhap là con trỏ hàm nhập từ import_from (nếu có)
static void make_dll(const char *path, const char *import_from, int refuse) {
    memset(dll, 0, sizeof dll); dll_at = 0x400;
    DWORD count = put(NULL, 8, 8), tls_index = put(NULL, 8, 8), tls_data = put("TLS!", 4, 4), mot = put("\xb8\x57\x04\x00\x00\xc3", 6, 16), bay = put("\xb8\x61\x1e\x00\x00\xc3", 6, 16);
    DWORD dem = put("\x8b\x05\0\0\0\0\xc3", 7, 16), entry = put("\xff\x05\0\0\0\0\xb8\1\0\0\0\xc3", 12, 16);
    w4(dem + 2, RVA(count) - RVA(dem + 6)); w4(entry + 2, RVA(count) - RVA(entry + 6)); if (refuse) dll[entry + 7] = 0;
    DWORD fwd, names[4], str[4], ed = put(NULL, 40, 4), fns = put(NULL, 28, 4), nm = put(NULL, 12, 4), ord = put(NULL, 6, 2); (void)names;
    str[0] = puts_("Chuyen"); str[1] = puts_("Dem"); str[2] = puts_("Mot"); str[3] = puts_("thu.dll"); fwd = puts_("KERNEL32.GetTickCount"); DWORD eend = dll_at;
    w4(ed + 12, RVA(str[3])); w4(ed + 16, 1); w4(ed + 20, 7); w4(ed + 24, 3); w4(ed + 28, RVA(fns)); w4(ed + 32, RVA(nm)); w4(ed + 36, RVA(ord));
    w4(fns, RVA(mot)); w4(fns + 4, RVA(dem)); w4(fns + 8, RVA(fwd)); w4(fns + 24, RVA(bay));
    for (int i = 0; i < 3; i++) w4(nm + 4 * i, RVA(str[i]));
    dll[ord] = 2; dll[ord + 2] = 1; dll[ord + 4] = 0;
    DWORD imp = 0, iat = 0;
    if (import_from) { DWORD lib = puts_(import_from), hint = put("\0\0Mot\0", 6, 2); iat = put(NULL, 16, 8); w8(iat, RVA(hint)); imp = put(NULL, 40, 4); w4(imp + 12, RVA(lib)); w4(imp + 16, RVA(iat)); }
    const ULONGLONG base = 0x5a0000000ull;
    DWORD tls = put(NULL, 40, 8); w8(tls, base + RVA(tls_data)); w8(tls + 8, base + RVA(tls_data) + 4); w8(tls + 16, base + RVA(tls_index));
    // tài nguyên: loại RCDATA (10), tên "ANH", ngôn ngữ 0x42a, 5 byte
    DWORD rs = put(NULL, 24, 8), l1 = put(NULL, 24, 4), l2 = put(NULL, 24, 4), leaf = put(NULL, 16, 4), rn = put(L"\3ANH", 8, 2), data = put("Vigil", 5, 4);
    dll[rs + 14] = 1; w4(rs + 16, 10); w4(rs + 20, 0x80000000u | (l1 - rs)); dll[l1 + 12] = 1; w4(l1 + 16, 0x80000000u | (rn - rs)); w4(l1 + 20, 0x80000000u | (l2 - rs)); dll[l2 + 14] = 1; w4(l2 + 16, 0x42a); w4(l2 + 20, leaf - rs); w4(leaf, RVA(data)); w4(leaf + 4, 5);
    DWORD rel = put(NULL, 16, 4); w4(rel, RVA(tls) & ~0xfffu); w4(rel + 4, 16); for (int i = 0; i < 3; i++) { WORD e = (WORD)(0xa000 | ((RVA(tls) & 0xfff) + 8 * i)); memcpy(dll + rel + 8 + 2 * i, &e, 2); }
    DWORD size = (dll_at + 0x1ff) & ~0x1ffu;
    IMAGE_DOS_HEADER *mz = (void *)dll; mz->e_magic = IMAGE_DOS_SIGNATURE; mz->e_lfanew = 0x80;
    IMAGE_NT_HEADERS64 *nt = (void *)(dll + 0x80); IMAGE_OPTIONAL_HEADER64 *o = &nt->OptionalHeader; IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION((nt->FileHeader.SizeOfOptionalHeader = sizeof *o, nt));
    nt->Signature = IMAGE_NT_SIGNATURE; nt->FileHeader.Machine = IMAGE_FILE_MACHINE_AMD64; nt->FileHeader.NumberOfSections = 1; nt->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL | IMAGE_FILE_LARGE_ADDRESS_AWARE;
    o->Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC; o->ImageBase = base; o->SectionAlignment = 0x1000; o->FileAlignment = 0x200; o->SizeOfImage = 0x4000; o->SizeOfHeaders = 0x400; o->AddressOfEntryPoint = RVA(entry); o->MajorSubsystemVersion = 6; o->Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI; o->NumberOfRvaAndSizes = 16;
    memcpy(s->Name, ".all", 4); s->Misc.VirtualSize = size - 0x400; s->VirtualAddress = 0x1000; s->SizeOfRawData = size - 0x400; s->PointerToRawData = 0x400; s->Characteristics = 0xe0000020;
    o->DataDirectory[0].VirtualAddress = RVA(ed); o->DataDirectory[0].Size = eend - ed;
    if (imp) { o->DataDirectory[1].VirtualAddress = RVA(imp); o->DataDirectory[1].Size = 40; }
    o->DataDirectory[2].VirtualAddress = RVA(rs); o->DataDirectory[2].Size = data + 5 - rs; o->DataDirectory[5].VirtualAddress = RVA(rel); o->DataDirectory[5].Size = 16; o->DataDirectory[9].VirtualAddress = RVA(tls); o->DataDirectory[9].Size = 40;
    dll_at = size;
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n; WriteFile(f, dll, size, &n, NULL); CloseHandle(f);
}
typedef int (*IntFn)(void);
static int call_(HMODULE m, const char *name) { IntFn f = (IntFn)(void *)GetProcAddress(m, name); return f ? f() : -1; }
static int seen_types; static BOOL CALLBACK on_name(HMODULE m, LPCSTR t, LPSTR n, LONG_PTR p) { (void)m; (void)p; seen_types += !IS_INTRESOURCE(n) && !strcmp(n, "ANH") && (ULONG_PTR)t == 10; return TRUE; }

static void loader(void) {
    HMODULE k = GetModuleHandleA("kernel32"), kb = GetModuleHandleA("KernelBase.dll"), m, x; char exe[MAX_PATH], t[MAX_PATH], dir[MAX_PATH], sub[MAX_PATH]; DWORD old;
    T("kernel32 và kernelbase cùng có mặt", k && kb && k != kb);
    // GetProcAddress chỉ tìm trong DLL được hỏi
    T("kernel32 không có hàm của thư viện C hay user32", !GetProcAddress(k, "sin") && !GetProcAddress(k, "MessageBoxA") && !GetProcAddress(GetModuleHandleA("ntdll"), "CreateFileW") && GetLastError() == ERROR_PROC_NOT_FOUND);
    T("hai lần hỏi cùng một địa chỉ, giống con trỏ nhập", (void *)GetProcAddress(k, "GetTickCount") == (void *)GetProcAddress(k, "GetTickCount") && (void *)GetProcAddress(k, "Sleep") == (void *)&Sleep);
    // đi bảng xuất của kernel32 bằng tay
    BYTE *b = (BYTE *)k; IMAGE_NT_HEADERS64 *nt = (void *)(b + *(LONG *)(b + 0x3c)); IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[0]; IMAGE_EXPORT_DIRECTORY *e = (void *)(b + dd.VirtualAddress);
    DWORD *nm = (void *)(b + e->AddressOfNames), *fn = (void *)(b + e->AddressOfFunctions), wrong = 0, order = 0; WORD *od = (void *)(b + e->AddressOfNameOrdinals);
    for (DWORD i = 0; i < e->NumberOfNames; i++) {
        const char *s = (char *)b + nm[i]; DWORD r = fn[od[i]]; if (i && strcmp((char *)b + nm[i - 1], s) >= 0) order++;
        if (r - dd.VirtualAddress >= dd.Size && ((void *)(b + r) != (void *)GetProcAddress(k, s) || r >= nt->OptionalHeader.SizeOfImage)) wrong++;
    }
    T("bảng xuất của kernel32", e->NumberOfNames > 600 && !wrong && !order); T("hàm nằm trong ảnh của DLL", GetModuleHandleExA(6, (LPCSTR)(void *)&Sleep, &m) && m == k);
    MEMORY_BASIC_INFORMATION mi; T("VirtualQuery trên hàm của Windows", VirtualQuery((void *)&Sleep, &mi, sizeof mi) && mi.AllocationBase == k && mi.Type == MEM_IMAGE && mi.Protect == PAGE_EXECUTE_READ);
    // móc hàm: ghi đè mấy byte đầu của GetTickCount
    BYTE *g = (BYTE *)(void *)GetProcAddress(k, "GetOEMCP"), keep[6]; T("mở khóa mã của kernel32", VirtualProtect(g, 6, PAGE_EXECUTE_READWRITE, &old) && old == PAGE_EXECUTE_READ);
    memcpy(keep, g, 6); memcpy(g, "\xb8\x34\x12\0\0\xc3", 6); FlushInstructionCache(GetCurrentProcess(), g, 6); T("hàm bị móc", GetOEMCP() == 0x1234); memcpy(g, keep, 6); VirtualProtect(g, 6, old, &old); FlushInstructionCache(GetCurrentProcess(), g, 6); T("gỡ móc", GetOEMCP() != 0x1234 && old == PAGE_EXECUTE_READWRITE);
    FAILS("unknown export", GetProcAddress(k, "VigilMissingR181"), ERROR_PROC_NOT_FOUND);
    FAILS("case-sensitive export", GetProcAddress(k, "gettickcount"), ERROR_PROC_NOT_FOUND);
    FAILS("unknown ordinal", GetProcAddress(k, (LPCSTR)65535), ERROR_INVALID_ORDINAL);
    // API set
    HMODULE down_shell = LoadLibraryA("api-ms-win-downlevel-shell32-l1-1-0.dll");
    T("downlevel shell32 -> shcore", down_shell && down_shell == GetModuleHandleA("shcore.dll"));
    if (down_shell) FreeLibrary(down_shell);
    HMODULE down_ver = LoadLibraryA("API-MS-WIN-DOWNLEVEL-VERSION-L1-1-0.DLL");
    T("downlevel version -> kernelbase", down_ver && down_ver == kb);
    if (down_ver) FreeLibrary(down_ver);
    T("unknown downlevel family", !LoadLibraryA("api-ms-win-downlevel-shell32-l9-1-0.dll"));
    T("API set trỏ về DLL chủ", LoadLibraryA("api-ms-win-core-synch-l1-2-0") == kb && GetModuleHandleA("api-ms-win-core-file-l1-2-99.dll") == kb && GetProcAddress(kb, "WaitOnAddress")); T("API set không có thật", !LoadLibraryA("api-ms-win-core-synch-l1-9-0.dll") && GetLastError() == ERROR_MOD_NOT_FOUND && !LoadLibraryA("ext-ms-win-khongco-l1-1-0.dll"));
    // PEB: kernel32 phải có trong danh sách, và đứng thứ ba theo thứ tự nạp
#ifdef _WIN64
    BYTE *peb = (BYTE *)__readgsqword(0x60), *ldr = *(BYTE **)(peb + 0x18); LIST_ENTRY *h = (LIST_ENTRY *)(ldr + 0x10), *l = h->Flink; int count = 0, third = 0; for (; l != h && count < 500; l = l->Flink) if (++count == 3) third = *(void **)((BYTE *)l + 0x30) == (void *)k;
    T("danh sách module trong PEB", *(void **)(peb + 0x10) == (void *)GetModuleHandleA(NULL) && third && count >= 4 && count < 500);
#endif

    GetModuleFileNameA(NULL, exe, sizeof exe); strcpy(dir, exe); PathRemoveFileSpecA(dir); CreateDirectoryA("C:\\nap", NULL); CreateDirectoryA("C:\\nap\\phu", NULL);
    make_dll("C:\\nap\\thu.dll", NULL, 0); T("LoadLibrary", (m = LoadLibraryA("C:\\nap\\thu.dll")) != NULL); if (!m) return;
    T("gọi hàm xuất, DllMain đã chạy một lần", call_(m, "Mot") == 1111 && call_(m, "Dem") == 1); T("xuất theo số", GetProcAddress(m, (LPCSTR)7) && ((IntFn)(void *)GetProcAddress(m, (LPCSTR)7))() == 7777 && !GetProcAddress(m, (LPCSTR)5) && !GetProcAddress(m, (LPCSTR)99)); T("chuyển tiếp", (void *)GetProcAddress(m, "Chuyen") == (void *)GetProcAddress(k, "GetTickCount"));
    T("nạp lần nữa là cùng module", LoadLibraryA("c:/NAP/THU.dll") == m && GetModuleHandleA("THU") == m && FreeLibrary(m) && GetModuleHandleA("thu.dll") == m); T("GetModuleFileName của DLL", GetModuleFileNameA(m, t, sizeof t) && !lstrcmpiA(t, "C:\\nap\\thu.dll"));
    HRSRC r = FindResourceA(m, "anh", (LPCSTR)10); T("tài nguyên có tên", r && SizeofResource(m, r) == 5 && !memcmp(LockResource(LoadResource(m, r)), "Vigil", 5)); T("liệt kê tài nguyên", EnumResourceNamesA(m, (LPCSTR)10, on_name, 0) && seen_types == 1); FAILS("không có loại đó", FindResourceA(m, "anh", (LPCSTR)11), ERROR_RESOURCE_TYPE_NOT_FOUND); FAILS("không có tên đó", FindResourceA(m, "khac", (LPCSTR)10), ERROR_RESOURCE_NAME_NOT_FOUND); FAILS("không có ngôn ngữ đó", FindResourceExA(m, (LPCSTR)10, "ANH", 0x407), ERROR_RESOURCE_LANG_NOT_FOUND);
    T("FreeLibrary gỡ hẳn", FreeLibrary(m) && !GetModuleHandleA("thu.dll") && VirtualQuery(m, &mi, sizeof mi) && mi.State == MEM_FREE);
    char strict_env[8] = { 0 };
    if (GetEnvironmentVariableA("VIGIL_DLL_STRICT", strict_env, sizeof strict_env) == 1 && strict_env[0] == '1') {
        make_dll("C:\\nap\\noexport.dll", "kernel32.dll", 0);
        FAILS("strict missing dependency export", LoadLibraryA("C:\\nap\\noexport.dll"), ERROR_PROC_NOT_FOUND);
        T("failed image removed", !GetModuleHandleA("noexport.dll"));
        DeleteFileA("C:\\nap\\noexport.dll");
    }
    make_dll("C:\\nap\\ghet.dll", NULL, 1); FAILS("DllMain từ chối", LoadLibraryA("C:\\nap\\ghet.dll"), ERROR_DLL_INIT_FAILED); T("DLL bị từ chối không còn trong danh sách", !GetModuleHandleA("ghet.dll"));
    // DLL cần DLL khác ở cùng thư mục con
    make_dll("C:\\nap\\phu\\duoi.dll", NULL, 0); make_dll("C:\\nap\\phu\\tren.dll", "duoi.dll", 0);
    FAILS("phụ thuộc không nằm trên đường tìm", LoadLibraryA("C:\\nap\\phu\\tren.dll"), ERROR_MOD_NOT_FOUND); T("LOAD_WITH_ALTERED_SEARCH_PATH", (m = LoadLibraryExA("C:\\nap\\phu\\tren.dll", NULL, LOAD_WITH_ALTERED_SEARCH_PATH)) && (x = GetModuleHandleA("duoi")) && call_(m, "Dem") == 1); T("gỡ cả DLL phụ thuộc", FreeLibrary(m) && !GetModuleHandleA("duoi") && !GetModuleHandleA("tren"));
    T("LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR", (m = LoadLibraryExA("C:\\nap\\phu\\tren.dll", NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)) && FreeLibrary(m)); T("SetDllDirectory", SetDllDirectoryA("C:\\nap\\phu") && GetDllDirectoryA(sizeof sub, sub) == 9 && !strcmp(sub, "C:\\nap\\phu") && (m = LoadLibraryA("tren.dll")) && FreeLibrary(m) && SetDllDirectoryA(NULL) && !LoadLibraryA("tren.dll"));
    DLL_DIRECTORY_COOKIE ck = AddDllDirectory(L"C:\\nap\\phu"); T("AddDllDirectory", ck && (m = LoadLibraryExA("tren.dll", NULL, LOAD_LIBRARY_SEARCH_USER_DIRS)) && FreeLibrary(m) && RemoveDllDirectory(ck) && !LoadLibraryExA("tren.dll", NULL, LOAD_LIBRARY_SEARCH_USER_DIRS));
    // DLL đặt cạnh EXE thắng bản tích hợp, bản trong System32 vẫn lấy được bằng đường dẫn đầy đủ
    snprintf(t, sizeof t, "%s\\xinput1_2.dll", dir); make_dll(t, NULL, 0); m = LoadLibraryA("xinput1_2.dll"); x = LoadLibraryA("C:\\Windows\\System32\\xinput1_2.dll"); T("DLL cạnh EXE thắng bản tích hợp", m && x && m != x && call_(m, "Mot") == 1111 && !GetProcAddress(x, "Mot") && GetProcAddress(x, "XInputGetState")); FreeLibrary(m); DeleteFileA(t);
    snprintf(t, sizeof t, "%s\\kernel32.dll", dir); make_dll(t, NULL, 0); T("kernel32 thì không", LoadLibraryA("kernel32.dll") == k); DeleteFileA(t);
    x = LoadLibraryExA("C:\\nap\\thu.dll", NULL, LOAD_LIBRARY_AS_DATAFILE); T("LOAD_LIBRARY_AS_DATAFILE", x && ((ULONG_PTR)x & 3) && !GetModuleHandleA("thu.dll") && FindResourceA(x, "ANH", (LPCSTR)10) && FreeLibrary(x));
    // tệp hỏng
    HANDLE f = CreateFileA("C:\\nap\\hong.dll", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD n; WriteFile(f, dll, 0x400, &n, NULL); CloseHandle(f); FAILS("DLL bị cắt cụt", LoadLibraryA("C:\\nap\\hong.dll"), ERROR_BAD_EXE_FORMAT); FAILS("không có tệp", LoadLibraryA("C:\\nap\\khong.dll"), ERROR_MOD_NOT_FOUND);
    int again = 0; for (int i = 0; i < 200; i++) { m = LoadLibraryA("C:\\nap\\thu.dll"); again += m && call_(m, "Dem") == 1 && FreeLibrary(m); } T("nạp rồi gỡ 200 lần", again == 200);
    DeleteFileA("C:\\nap\\thu.dll"); DeleteFileA("C:\\nap\\ghet.dll"); DeleteFileA("C:\\nap\\hong.dll"); DeleteFileA("C:\\nap\\phu\\duoi.dll"); DeleteFileA("C:\\nap\\phu\\tren.dll"); RemoveDirectoryA("C:\\nap\\phu"); RemoveDirectoryA("C:\\nap");
}

#endif
// shlwapi, shell32, version, userenv, wtsapi32, powrprof, và phần thêm của kernel32
#undef GET
#define GET(dll, ret, name, args) ret (WINAPI *name) args = (void *)GetProcAddress(LoadLibraryA(dll), #name)
static int fmt_a(char *o, int n, const char *f, ...) { va_list a; va_start(a, f); int r = wvnsprintfA(o, n, f, a); va_end(a); return r; }
static void shell(void) {
    char b[400], full[300]; WCHAR w[300]; DWORD n; const char *s = "Hello World hello";
    T("StrChrI, StrRChr", StrChrIA(s, 'w') == s + 6 && StrRChrA(s, NULL, 'l') == s + 15 && StrRChrA(s, s + 5, 'l') == s + 3); T("StrSpn, StrCSpn, StrPBrk", StrSpnA("aabbc", "ab") == 4 && StrCSpnA("xyz1", "0123") == 3 && StrPBrkA(s, " W") == s + 5); T("StrRStrI", StrRStrIA(s, NULL, "HELLO") == s + 12);
    T("wnsprintf cắt đúng", wnsprintfA(b, 5, "%d-%s", 12, "abcdef") == -1 && !strcmp(b, "12-a") && fmt_a(b, 50, "%05d|%s|%c", 42, "x", 'y') == 9 && !strcmp(b, "00042|x|y")); T("wnsprintfW", wnsprintfW(w, 50, L"%s %u", L"mèo", 7u) == 5 && !wcscmp(w, L"mèo 7"));
    __int64 v = 0; T("StrToInt64Ex", StrToInt64ExA("0x1F", STIF_SUPPORT_HEX, &v) && v == 31 && StrToInt64ExA("-77", 0, &v) && v == -77 && !StrToInt64ExA("abc", 0, &v)); T("StrFormatKBSize", StrFormatKBSizeA(1234567, b, 50) && !strcmp(b, "1,206 KB"));
    T("PathCommonPrefix", PathCommonPrefixA("C:\\win\\desk\\a", "C:\\WIN\\desk\\b", b) == 11 && !strcmp(b, "C:\\win\\desk")); T("PathCompactPathEx", PathCompactPathExA(b, "C:\\mot\\hai\\ba\\tep.txt", 16, 0) && strlen(b) == 15 && strstr(b, "...\\tep.txt")); T("PathSkipRoot", !strcmp(PathSkipRootA("C:\\a\\b"), "a\\b") && !strcmp(PathSkipRootA("\\\\may\\chung\\x"), "x")); T("PathMatchSpecEx", PathMatchSpecExA("anh.PNG", "*.jpg;*.png", PMSF_MULTIPLE) == S_OK && PathMatchSpecExA("a.txt", "*.jpg", PMSF_NORMAL) == S_FALSE);
    strcpy(b, "\"C:\\a b\\x.dll\",-12"); T("PathParseIconLocation", PathParseIconLocationA(b) == -12 && !strcmp(b, "C:\\a b\\x.dll")); strcpy(b, "\"C:\\a b\\x.exe\" /s"); PathRemoveArgsA(b); T("PathRemoveArgs", !strncmp(b, "\"C:\\a b\\x.exe\"", 14) && !strstr(b, "/s")); T("PathIsPrefix, PathIsSameRoot", PathIsPrefixA("C:\\", "c:\\x") && !PathIsPrefixA("C:\\ab", "C:\\abc") && PathIsSameRootA("C:\\a", "c:\\b"));
    #define URL(name, call, want) n = sizeof b; T(name, (call) == S_OK && !strcmp(b, want))
    URL("UrlCombine ..", UrlCombineA("http://a.vn/b/c/d?q=1", "../x.html", b, &n, 0), "http://a.vn/b/x.html"); URL("UrlCombine /", UrlCombineA("https://a.vn/b/c", "/y", b, &n, 0), "https://a.vn/y"); URL("UrlCombine ?", UrlCombineA("http://a.vn/b/c?q", "?z=2", b, &n, 0), "http://a.vn/b/c?z=2"); URL("UrlCanonicalize", UrlCanonicalizeA("HTTP://A.VN/x/./y/../z", b, &n, 0), "http://a.vn/x/z"); URL("UrlEscape", UrlEscapeA("http://a.vn/hai ba", b, &n, 0), "http://a.vn/hai%20ba"); URL("UrlUnescape", UrlUnescapeA("a%20b%2Fc", b, &n, 0), "a b/c");
    URL("UrlCreateFromPath", UrlCreateFromPathA("C:\\a b\\c.txt", b, &n, 0), "file:///C:/a%20b/c.txt"); URL("PathCreateFromUrl", PathCreateFromUrlA("file:///C:/a%20b/c.txt", b, &n, 0), "C:\\a b\\c.txt"); URL("UrlGetPart host", UrlGetPartA("http://u:p@may.vn:81/x?y#z", b, &n, URL_PART_HOSTNAME, 0), "may.vn"); URL("UrlGetPart port", UrlGetPartA("http://u:p@may.vn:81/x?y#z", b, &n, URL_PART_PORT, 0), "81"); URL("UrlGetPart query", UrlGetPartA("http://may.vn/x?y=1#z", b, &n, URL_PART_QUERY, 0), "y=1"); n = 3; T("thiếu chỗ báo cỡ cần", UrlEscapeA("abcd", b, &n, 0) == E_POINTER && n == 5); T("PathIsURL, UrlIs", PathIsURLA("http://x") && !PathIsURLA("C:\\x") && UrlIsFileUrlA("file:///c"));
    LPITEMIDLIST id = NULL; T("PIDL đi rồi về", (id = ILCreateFromPathA("C:\\Windows")) && SHGetPathFromIDListA(id, b) && !strcmp(b, "C:\\Windows")); ILFree(id); T("SHParseDisplayName", SHParseDisplayName(L"C:\\Windows\\System32", NULL, &id, 0, NULL) == S_OK && SHGetPathFromIDListW(id, w) && !wcscmp(w, L"C:\\Windows\\System32")); ILFree(id); T("SHGetSpecialFolderLocation", SHGetSpecialFolderLocation(NULL, CSIDL_WINDOWS, &id) == S_OK && SHGetPathFromIDListA(id, b) && !strcmp(b, "C:\\Windows")); ILFree(id);
    SHFILEINFOA fi; GetModuleFileNameA(NULL, full, 300); T("SHGetFileInfo", SHGetFileInfoA(full, 0, &fi, sizeof fi, SHGFI_DISPLAYNAME | SHGFI_TYPENAME | SHGFI_ATTRIBUTES) && !_stricmp(fi.szDisplayName, PathFindFileNameA(full)) && !strcmp(fi.szTypeName, "Application")); T("SHGFI_EXETYPE", LOWORD(SHGetFileInfoA(full, 0, &fi, sizeof fi, SHGFI_EXETYPE)) == 0x4550);
    CreateDirectoryA("C:\\shop", NULL); CreateDirectoryA("C:\\shop\\a", NULL); HANDLE h = CreateFileA("C:\\shop\\a\\1.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CloseHandle(h); h = CreateFileA("C:\\shop\\a\\2.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CloseHandle(h); SHFILEOPSTRUCTA op = { NULL, FO_COPY, "C:\\shop\\a\0", "C:\\shop\\b\0", FOF_NO_UI, 0, NULL, NULL }; T("SHFileOperation chép cây", !SHFileOperationA(&op) && GetFileAttributesA("C:\\shop\\b\\1.txt") != ~0u); op.wFunc = FO_DELETE; op.pFrom = "C:\\shop\\a\\*.txt\0"; op.pTo = NULL; T("SHFileOperation xóa theo mẫu", !SHFileOperationA(&op) && GetFileAttributesA("C:\\shop\\a\\1.txt") == ~0u && GetFileAttributesA("C:\\shop\\a") != ~0u); op.pFrom = "C:\\shop\0"; T("SHFileOperation xóa cả cây", !SHFileOperationA(&op) && GetFileAttributesA("C:\\shop") == ~0u);
    T("ShellExecute tệp không có", (INT_PTR)ShellExecuteA(NULL, "open", "C:\\khong co.exe", NULL, NULL, 0) == ERROR_FILE_NOT_FOUND); T("ShellExecute không có chương trình nhận", (INT_PTR)ShellExecuteA(NULL, "open", "C:\\Windows\\win.ini", NULL, NULL, 0) <= 32);

    // tệp DLL hệ thống nhìn thấy được và đọc ra phiên bản
    GET("version.dll", DWORD, GetFileVersionInfoSizeW, (LPCWSTR, LPDWORD)); GET("version.dll", BOOL, GetFileVersionInfoW, (LPCWSTR, DWORD, DWORD, LPVOID)); GET("version.dll", BOOL, VerQueryValueW, (LPCVOID, LPCWSTR, LPVOID *, PUINT)); BYTE vi[8192]; VS_FIXEDFILEINFO *fx = NULL; UINT z = 0; WCHAR *t = NULL; DWORD vs = GetFileVersionInfoSizeW(L"C:\\Windows\\System32\\kernel32.dll", NULL);
    T("phiên bản của kernel32.dll", vs && vs < sizeof vi && GetFileVersionInfoW(L"C:\\Windows\\System32\\kernel32.dll", 0, vs, vi) && VerQueryValueW(vi, L"\\", (void **)&fx, &z) && z == 52 && fx->dwSignature == 0xFEEF04BD && HIWORD(fx->dwProductVersionMS) == 10 && HIWORD(fx->dwProductVersionLS) == 26100); T("chuỗi trong khối phiên bản", VerQueryValueW(vi, L"\\StringFileInfo\\040904B0\\OriginalFilename", (void **)&t, &z) && t && !wcscmp(t, L"kernel32.dll")); T("DLL hệ thống có trên đĩa", GetFileAttributesA("C:\\Windows\\System32\\ntdll.dll") != ~0u && PathFileExistsA("C:\\Windows\\System32\\ole32.dll")); T("nạp theo đường dẫn vẫn là bản tích hợp", LoadLibraryA("C:\\Windows\\System32\\kernel32.dll") == GetModuleHandleA("kernel32"));

    GET("userenv.dll", BOOL, GetUserProfileDirectoryA, (HANDLE, LPSTR, LPDWORD)); GET("userenv.dll", BOOL, CreateEnvironmentBlock, (LPVOID *, HANDLE, BOOL)); GET("userenv.dll", BOOL, DestroyEnvironmentBlock, (LPVOID)); n = 2; T("GetUserProfileDirectory hỏi cỡ", !GetUserProfileDirectoryA((HANDLE)-4, b, &n) && GetLastError() == ERROR_INSUFFICIENT_BUFFER && n > 2); T("GetUserProfileDirectory", GetUserProfileDirectoryA((HANDLE)-4, b, &n) && !strncmp(b, "C:\\Users\\", 9)); void *env = NULL; T("CreateEnvironmentBlock", CreateEnvironmentBlock(&env, NULL, FALSE) && env && *(WCHAR *)env && DestroyEnvironmentBlock(env));
    GET("wtsapi32.dll", BOOL, WTSQuerySessionInformationA, (HANDLE, DWORD, int, LPSTR *, DWORD *)); GET("wtsapi32.dll", void, WTSFreeMemory, (PVOID)); LPSTR u = NULL; char me[64]; DWORD mn = 64; GetUserNameA(me, &mn); T("WTSQuerySessionInformation", WTSQuerySessionInformationA(NULL, -1, 5, &u, &n) && !strcmp(u, me)); WTSFreeMemory(u);
    GET("powrprof.dll", LONG, CallNtPowerInformation, (int, PVOID, ULONG, PVOID, ULONG)); SYSTEM_INFO si; GetSystemInfo(&si); DWORD ppi[64 * 6]; T("CallNtPowerInformation", !CallNtPowerInformation(11, NULL, 0, ppi, si.dwNumberOfProcessors * 24) && ppi[1] > 100 && CallNtPowerInformation(11, NULL, 0, ppi, 4) == (LONG)0xC0000023);

    T("IdnToAscii", IdnToAscii(0, L"bücher.example", -1, w, 300) == 22 && !wcscmp(w, L"xn--bcher-kva.example")); WCHAR w2[100]; T("IdnToUnicode", IdnToUnicode(0, w, -1, w2, 100) == 15 && !wcscmp(w2, L"bücher.example")); T("GetGeoInfo", GetGeoInfoA(244, GEO_ISO2, b, 10, 0) == 3 && !strcmp(b, "US"));
    ULONG64 up = 0; GET("api-ms-win-core-realtime-l1-1-1.dll", void, QueryInterruptTime, (ULONG64 *)); QueryInterruptTime(&up); ULONG64 shared = *(volatile ULONG64 *)0x7FFE0008, tick = GetTickCount64(); T("GetTickCount64 và trang chung cùng đồng hồ", shared / 10000 + 100 > tick && tick + 100 > shared / 10000 && up / 10000 + 100 > tick); HANDLE mem = CreateMemoryResourceNotification(HighMemoryResourceNotification); BOOL hi = FALSE; T("thông báo bộ nhớ", QueryMemoryResourceNotification(mem, &hi) && hi && WaitForSingleObject(mem, 0) == 0); CloseHandle(mem);
}
// Phần ntdll mà trình gỡ gói, trình bảo vệ và thư viện chạy của Rust, Go hay gọi thẳng
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } US; typedef struct { ULONG Length; HANDLE Root; US *Name; ULONG Attr; void *Sd, *Qos; } OA; typedef struct { ULONG_PTR Status, Info; } IOSB;
static void native(void) {
    #define NTF(name, args) LONG (NTAPI *name) args = (void *)GetProcAddress(GetModuleHandleA("ntdll"), #name)
    NTF(NtCreateSection, (HANDLE *, ULONG, OA *, LARGE_INTEGER *, ULONG, ULONG, HANDLE)); NTF(NtMapViewOfSection, (HANDLE, HANDLE, PVOID *, ULONG_PTR, SIZE_T, LARGE_INTEGER *, SIZE_T *, ULONG, ULONG, ULONG)); NTF(NtUnmapViewOfSection, (HANDLE, PVOID)); NTF(NtDuplicateObject, (HANDLE, HANDLE, HANDLE, HANDLE *, ULONG, ULONG, ULONG)); NTF(NtQueryObject, (HANDLE, ULONG, void *, ULONG, ULONG *)); NTF(NtQueryDirectoryFile, (HANDLE, HANDLE, void *, void *, IOSB *, void *, ULONG, ULONG, BOOLEAN, US *, BOOLEAN)); NTF(NtQueryVolumeInformationFile, (HANDLE, IOSB *, void *, ULONG, ULONG)); NTF(NtClose, (HANDLE));
    T("ntdll có sẵn", GetModuleHandleA("ntdll") != NULL);
    if (!NtCreateSection || !NtMapViewOfSection || !NtUnmapViewOfSection || !NtDuplicateObject ||
        !NtQueryObject || !NtQueryDirectoryFile || !NtQueryVolumeInformationFile || !NtClose) {
        T("tìm các hàm Nt của section và tệp", 0);
        return;
    }
    HANDLE s = NULL, d = NULL; LARGE_INTEGER size = { .QuadPart = 0x12000 }; void *a = NULL, *b = NULL; SIZE_T n = 0; T("NtCreateSection", !NtCreateSection(&s, SECTION_ALL_ACCESS, NULL, &size, PAGE_READWRITE, SEC_COMMIT, NULL) && s); T("NtMapViewOfSection hai lần", !NtMapViewOfSection(s, (HANDLE)-1, &a, 0, 0, NULL, &n, 2, 0, PAGE_READWRITE) && n == 0x12000 && (n = 0, !NtMapViewOfSection(s, (HANDLE)-1, &b, 0, 0, NULL, &n, 2, 0, PAGE_READONLY)) && a != b); if (a && b) { *(int *)a = 99; T("chung bộ nhớ", *(volatile int *)b == 99); } T("NtUnmapViewOfSection", !NtUnmapViewOfSection((HANDLE)-1, a) && !NtUnmapViewOfSection((HANDLE)-1, b) && NtUnmapViewOfSection((HANDLE)-1, a)); T("NtDuplicateObject", !NtDuplicateObject((HANDLE)-1, s, (HANDLE)-1, &d, 0, 0, 2) && d != s && !NtClose(d)); BYTE q[1024]; ULONG got; T("NtQueryObject loại", !NtQueryObject(s, 2, q, sizeof q, &got) && !wcscmp(((US *)q)->Buffer, L"Section")); NtClose(s);
    IOSB io; HANDLE dir = CreateFileA("C:\\Windows", GENERIC_READ, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL); US pat = { 16, 18, L"System32" }; BYTE __attribute__((aligned(8))) e[2048]; T("NtQueryDirectoryFile có mẫu", !NtQueryDirectoryFile(dir, NULL, NULL, NULL, &io, e, sizeof e, 1, FALSE, &pat, TRUE) && *(ULONG *)(e + 60) == 16 && !_wcsnicmp((WCHAR *)(e + 64), L"System32", 8) && *(ULONG *)e == 0); T("hết danh sách", NtQueryDirectoryFile(dir, NULL, NULL, NULL, &io, e, sizeof e, 1, FALSE, NULL, FALSE) == (LONG)0x80000006); T("NtQueryVolumeInformationFile", !NtQueryVolumeInformationFile(dir, &io, e, sizeof e, 3) && *(ULONG *)(e + 20) == 512); CloseHandle(dir);
    NTF(RtlIntegerToUnicodeString, (ULONG, ULONG, US *)); NTF(RtlUnicodeStringToInteger, (US *, ULONG, ULONG *)); NTF(RtlUpcaseUnicodeString, (US *, US *, BOOLEAN)); NTF(RtlAppendUnicodeToString, (US *, PCWSTR)); NTF(RtlGUIDFromString, (US *, GUID *)); NTF(RtlDosPathNameToNtPathName_U_WithStatus, (PCWSTR, US *, PWSTR *, void *)); NTF(RtlUnicodeToUTF8N, (char *, ULONG, ULONG *, PCWSTR, ULONG)); NTF(RtlIpv4StringToAddressA, (const char *, BOOLEAN, const char **, void *)); BOOLEAN (NTAPI *RtlTimeFieldsToTime_)(SHORT *, LARGE_INTEGER *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "RtlTimeFieldsToTime"); void (NTAPI *RtlTimeToTimeFields_)(LARGE_INTEGER *, SHORT *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "RtlTimeToTimeFields"); void (NTAPI *RtlFreeUnicodeString_)(US *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "RtlFreeUnicodeString");
    WCHAR w[64]; US u = { 0, sizeof w, w }, up; ULONG v = 0; T("RtlIntegerToUnicodeString", !RtlIntegerToUnicodeString(0xBEEF, 16, &u) && u.Length == 8 && !wcsncmp(w, L"BEEF", 4) && !RtlUnicodeStringToInteger(&u, 16, &v) && v == 0xBEEF); T("RtlAppendUnicodeToString", !RtlAppendUnicodeToString(&u, L"é!") && u.Length == 12); T("RtlUpcaseUnicodeString", !RtlUpcaseUnicodeString(&up, &u, TRUE) && up.Length == 12 && up.Buffer[4] == L'É'); RtlFreeUnicodeString_(&up); US gs = { 76, 78, L"{01020304-0506-0708-090A-0B0C0D0E0F10}" }; GUID g; T("RtlGUIDFromString", !RtlGUIDFromString(&gs, &g) && g.Data1 == 0x01020304 && g.Data4[7] == 0x10);
    PWSTR part = NULL; T("RtlDosPathNameToNtPathName_U", !RtlDosPathNameToNtPathName_U_WithStatus(L"C:\\Windows\\win.ini", &up, &part, NULL) && !wcscmp(up.Buffer, L"\\??\\C:\\Windows\\win.ini") && !wcscmp(part, L"win.ini")); RtlFreeUnicodeString_(&up); char c[8]; T("RtlUnicodeToUTF8N", !RtlUnicodeToUTF8N(c, 8, &v, L"é!", 4) && v == 3 && (BYTE)c[0] == 0xC3); BYTE ip[4]; const char *end; T("RtlIpv4StringToAddress", !RtlIpv4StringToAddressA("192.168.1.20:80", TRUE, &end, ip) && ip[0] == 192 && ip[3] == 20 && *end == ':'); SHORT tf[8] = { 2026, 12, 24, 23, 59, 58, 999, 0 }, tb[8]; LARGE_INTEGER ft; T("RtlTimeFieldsToTime", RtlTimeFieldsToTime_(tf, &ft) && (RtlTimeToTimeFields_(&ft, tb), !memcmp(tf, tb, 14)) && tb[7] == 4);
    NTF(NtCreateIoCompletion, (HANDLE *, ULONG, OA *, ULONG)); NTF(NtSetIoCompletion, (HANDLE, ULONG_PTR, ULONG_PTR, LONG, ULONG_PTR)); NTF(NtRemoveIoCompletion, (HANDLE, ULONG_PTR *, ULONG_PTR *, IOSB *, LARGE_INTEGER *)); HANDLE port; ULONG_PTR k, x; LARGE_INTEGER to = { .QuadPart = -100000 }; T("cổng hoàn tất kiểu Nt", !NtCreateIoCompletion(&port, 0x1F0003, NULL, 0) && !NtSetIoCompletion(port, 5, 6, 0, 7) && !NtRemoveIoCompletion(port, &k, &x, &io, &to) && k == 5 && x == 6 && io.Info == 7 && NtRemoveIoCompletion(port, &k, &x, &io, &to) == 0x102); NtClose(port);
    ULONG bits[2] = { 0, 0 }; struct { ULONG n; ULONG *b; } bm = { 64, bits }; ULONG (NTAPI *RtlFindClearBitsAndSet)(void *, ULONG, ULONG) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "RtlFindClearBitsAndSet"); T("RtlFindClearBitsAndSet", RtlFindClearBitsAndSet(&bm, 30, 0) == 0 && RtlFindClearBitsAndSet(&bm, 10, 0) == 30 && bits[1] == 0xFF && RtlFindClearBitsAndSet(&bm, 30, 0) == ~0u);
}

// PathCch, bảng AVL, LZNT1, ống kiểu Nt, hẹn giờ kiểu Rtl
typedef struct { BYTE raw[104]; } AVL; static int avl_live;
static int NTAPI avl_cmp(AVL *t, void *a, void *b) { (void)t; int x = *(int *)a, y = *(int *)b; return x < y ? 0 : x > y ? 1 : 2; }
static void *NTAPI avl_alloc(AVL *t, ULONG n) { (void)t; avl_live++; return malloc(n); }
static void NTAPI avl_free(AVL *t, void *p) { (void)t; avl_live--; free(p); }
static LONG timer_hits; static void CALLBACK timer_hit(void *a, BOOLEAN b) { (void)b; InterlockedIncrement((LONG *)a); }
static void native2(void) {
    #define CCH(name, args) HRESULT (WINAPI *name) args = (void *)GetProcAddress(LoadLibraryA("api-ms-win-core-path-l1-1-0.dll"), #name)
    CCH(PathCchCombineEx, (PWSTR, size_t, PCWSTR, PCWSTR, ULONG)); CCH(PathCchCanonicalizeEx, (PWSTR, size_t, PCWSTR, ULONG)); CCH(PathCchSkipRoot, (PCWSTR, PCWSTR *)); CCH(PathCchRemoveFileSpec, (PWSTR, size_t)); CCH(PathCchAddExtension, (PWSTR, size_t, PCWSTR)); CCH(PathCchRenameExtension, (PWSTR, size_t, PCWSTR)); CCH(PathCchStripToRoot, (PWSTR, size_t));
    WCHAR w[300]; PCWSTR e;
    T("có PathCchCombineEx", PathCchCombineEx);
    if (!PathCchCombineEx) return;
    T("PathCchCombineEx tương đối", !PathCchCombineEx(w, 300, L"C:\\a\\b", L"..\\c\\.\\d.txt", 0) && !wcscmp(w, L"C:\\a\\c\\d.txt"));
    T("PathCchCombineEx từ gốc ổ", !PathCchCombineEx(w, 300, L"C:\\a\\b", L"\\x", 0) && !wcscmp(w, L"C:\\x"));
    T("PathCchCombineEx đổi ổ", !PathCchCombineEx(w, 300, L"C:\\a", L"D:\\y", 0) && !wcscmp(w, L"D:\\y"));
    T("PathCchCombineEx thiếu chỗ", PathCchCombineEx(w, 4, L"C:\\a", L"b", 0) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)); T("PathCchCanonicalizeEx", !PathCchCanonicalizeEx(w, 300, L"C:\\..\\..\\a\\", 0) && !wcscmp(w, L"C:\\a\\") && !PathCchCanonicalizeEx(w, 300, L"\\\\?\\C:\\x\\y\\..", 0) && !wcscmp(w, L"C:\\x"));
    T("PathCchSkipRoot", !PathCchSkipRoot(L"\\\\may\\chung\\tep", &e) && !wcscmp(e, L"tep") && PathCchSkipRoot(L"a\\b", &e) == E_INVALIDARG); wcscpy(w, L"C:\\a\\b.txt"); T("PathCchRemoveFileSpec", !PathCchRemoveFileSpec(w, 300) && !wcscmp(w, L"C:\\a") && !PathCchRemoveFileSpec(w, 300) && !wcscmp(w, L"C:\\") && PathCchRemoveFileSpec(w, 300) == S_FALSE); wcscpy(w, L"C:\\a.b\\c"); T("đuôi tệp", !PathCchAddExtension(w, 300, L"txt") && !wcscmp(w, L"C:\\a.b\\c.txt") && PathCchAddExtension(w, 300, L".x") == S_FALSE && !PathCchRenameExtension(w, 300, L".md") && !wcscmp(w, L"C:\\a.b\\c.md") && !PathCchStripToRoot(w, 300) && !wcscmp(w, L"C:\\")); T("chỉ kernelbase có PathCch", !GetProcAddress(GetModuleHandleA("kernel32"), "PathCchCombineEx"));

    NTF(RtlDecompressBuffer, (USHORT, BYTE *, ULONG, const BYTE *, ULONG, ULONG *)); NTF(RtlCompressBuffer, (USHORT, const BYTE *, ULONG, BYTE *, ULONG, ULONG, ULONG *, void *)); static const BYTE lz[] = { 0x38, 0xb0, 0x88, 0x46, 0x23, 0x20, 0x00, 0x20, 0x47, 0x20, 0x41, 0x00, 0x10, 0xa2, 0x47, 0x01, 0xa0, 0x45, 0x20, 0x44, 0x00, 0x08, 0x45, 0x01, 0x50, 0x79, 0x00, 0xc0, 0x45, 0x20, 0x05, 0x24, 0x13, 0x88, 0x05, 0xb4, 0x02, 0x4a, 0x44, 0xef, 0x03, 0x58, 0x02, 0x8c, 0x09, 0x16, 0x01, 0x48, 0x45, 0x00, 0xbe, 0x00, 0x9e, 0x00, 0x04, 0x01, 0x18, 0x90, 0x00 };
    BYTE o[512], z[9000], back[9000]; ULONG n = 0; T("LZNT1 mẫu của MS-XCA", !RtlDecompressBuffer(2, o, sizeof o, lz, sizeof lz, &n) && n == 142 && !strcmp((char *)o, "F# F# G A A G F# E D D E F# F# E E F# F# G A A G F# E D D E F# E D D E E F# D E F# G F# D E F# G F# E D E A F# F# G A A G F# E D D E F# E D D")); BYTE src[8000]; for (int i = 0; i < 8000; i++) src[i] = (BYTE)(i * 7 >> 3); T("nén rồi giải", !RtlCompressBuffer(2, src, 8000, z, sizeof z, 4096, &n, back) && !RtlDecompressBuffer(2, back, 8000, z, n, &n) && n == 8000 && !memcmp(src, back, 8000));

    AVL t; BOOLEAN fresh; HMODULE nt = GetModuleHandleA("ntdll"); void (NTAPI *init)(AVL *, void *, void *, void *, void *) = (void *)GetProcAddress(nt, "RtlInitializeGenericTableAvl"); void *(NTAPI *ins)(AVL *, void *, ULONG, BOOLEAN *) = (void *)GetProcAddress(nt, "RtlInsertElementGenericTableAvl"), *(NTAPI *look)(AVL *, void *) = (void *)GetProcAddress(nt, "RtlLookupElementGenericTableAvl"), *(NTAPI *each)(AVL *, BOOLEAN) = (void *)GetProcAddress(nt, "RtlEnumerateGenericTableAvl"); BOOLEAN (NTAPI *del)(AVL *, void *) = (void *)GetProcAddress(nt, "RtlDeleteElementGenericTableAvl");
    init(&t, avl_cmp, avl_alloc, avl_free, NULL); BOOL good = TRUE; for (int i = 0; i < 200; i++) { int k = i * 73 % 200; ins(&t, &k, 4, &fresh); good &= fresh; } int k = 5; T("bảng AVL thêm, tìm", good && ins(&t, &k, 4, &fresh) == look(&t, &k) && !fresh); int want = 0; for (int *p = each(&t, TRUE); p; p = each(&t, FALSE)) good &= *p == want++; T("duyệt theo thứ tự", good && want == 200); for (k = 0; k < 200; k++) good &= del(&t, &k); T("xóa hết", good && !avl_live && !del(&t, &k));

    // đúng cách bộ thư viện chuẩn của Rust tạo ống cho tiến trình con
    NTF(NtOpenFile, (HANDLE *, ULONG, OA *, IOSB *, ULONG, ULONG)); NTF(NtCreateNamedPipeFile, (HANDLE *, ULONG, OA *, IOSB *, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, ULONG, LARGE_INTEGER *)); IOSB io; WCHAR dn[] = L"\\Device\\NamedPipe\\"; US name = { sizeof dn - 2, sizeof dn, dn }, none = { 0, 0, NULL }; OA oa = { sizeof oa, NULL, &name, 0, NULL, NULL }; HANDLE root = NULL, srv = NULL, cli = NULL; LARGE_INTEGER to = { .QuadPart = -500000 };
    T("mở thư mục ống", !NtOpenFile(&root, GENERIC_READ | SYNCHRONIZE, &oa, &io, 3, 0x20)); oa.Root = root; oa.Name = &none; T("NtCreateNamedPipeFile không tên", !NtCreateNamedPipeFile(&srv, GENERIC_READ | SYNCHRONIZE, &oa, &io, FILE_SHARE_WRITE, 2, 0x20, 0, 0, 0, 1, 65536, 65536, &to) && srv); oa.Root = srv; T("mở đầu kia theo handle", !NtOpenFile(&cli, GENERIC_WRITE | SYNCHRONIZE, &oa, &io, 0, 0x60) && cli); DWORD m; char b[8] = { 0 }; T("ghi, đọc qua ống", WriteFile(cli, "abc", 3, &m, NULL) && ReadFile(srv, b, 8, &m, NULL) && m == 3 && !strcmp(b, "abc")); CloseHandle(cli); T("đầu kia đóng", !ReadFile(srv, b, 8, &m, NULL) && GetLastError() == ERROR_BROKEN_PIPE); CloseHandle(srv); CloseHandle(root);
    NTF(RtlCreateTimerQueue, (HANDLE *)); NTF(RtlCreateTimer, (HANDLE, HANDLE *, void *, void *, DWORD, DWORD, ULONG)); NTF(RtlDeleteTimerQueueEx, (HANDLE, HANDLE)); HANDLE q, tm; T("RtlCreateTimer", !RtlCreateTimerQueue(&q) && !RtlCreateTimer(q, &tm, timer_hit, &timer_hits, 5, 5, 0) && (Sleep(200), timer_hits >= 3) && !RtlDeleteTimerQueueEx(q, INVALID_HANDLE_VALUE));
}

// Hàm thêm ở nt_them_nhan.c, và hai lớp nhớ sẵn (heap theo luồng, danh sách thư mục): đúng cả khi tệp đổi tên, thêm, xóa
static DWORD WINAPI heap_other(void *a) { void **v = a; int bad_ = 0; for (int i = 0; i < 4000; i++) { if (HeapSize(v[4000], 0, v[i]) != (SIZE_T)(i % 700 + 1) || *(unsigned char *)v[i] != (unsigned char)i) bad_++; HeapFree(v[4000], 0, v[i]); } return bad_; }
static int NTAPI gen_cmp(void *t, void *a, void *b) { (void)t; int x = *(int *)a, y = *(int *)b; return x < y ? 0 : x > y ? 1 : 2; }
static void *NTAPI gen_alloc(void *t, ULONG n) { (void)t; return malloc(n); }
static void NTAPI gen_free(void *t, void *p) { (void)t; free(p); }
static BOOL CALLBACK mod_seen(PCSTR name, DWORD64 base, ULONG size, void *ctx) { (void)name; if (base && size) ++*(int *)ctx; return TRUE; }
#undef GET
#define GET(dll, ret, name, args) typedef ret (WINAPI *name##_t) args; name##_t name##_p = (name##_t)(ULONG_PTR)GetProcAddress(LoadLibraryA(dll), #name); T("có " #name, name##_p)
static void more(void) {
    static void *v[4001]; HANDLE h = HeapCreate(0, 0, 0), t; DWORD r = 9; v[4000] = h; int good = 1;
    for (int i = 0; i < 4000; i++) { v[i] = HeapAlloc(h, i & 1 ? HEAP_ZERO_MEMORY : 0, i % 700 + 1); good &= !((ULONG_PTR)v[i] & 15) && (!(i & 1) || !((char *)v[i])[i % 700]); *(unsigned char *)v[i] = (unsigned char)i; }
    PROCESS_HEAP_ENTRY e = { 0 }; int n = 0; SIZE_T sum = 0; while (HeapWalk(h, &e)) if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) n++, sum += e.cbData; SIZE_T want = 0; for (int i = 0; i < 4000; i++) want += i % 700 + 1;
    T("4000 khối thẳng hàng 16, đúng số 0", good); T("HeapWalk đủ khối, đủ cỡ", n == 4000 && sum == want); t = CreateThread(NULL, 0, heap_other, v, 0, NULL); WaitForSingleObject(t, INFINITE); GetExitCodeThread(t, &r); CloseHandle(t); T("luồng khác thả khối", r == 0);
    memset(&e, 0, sizeof e); T("heap trống sau khi thả", HeapWalk(h, &e) && e.wFlags & PROCESS_HEAP_REGION && !HeapWalk(h, &e) && GetLastError() == ERROR_NO_MORE_ITEMS); HeapDestroy(h);
    char *m = malloc(40); T("malloc nằm trong heap của tiến trình", HeapSize(GetProcessHeap(), 0, m) == 40); m = realloc(m, 9000); m[8999] = 1; free(m); m = _strdup("abc"); free(m);

    CreateDirectoryA("C:\\nhan", NULL); CreateDirectoryA("C:\\nhan\\Kho", NULL); HANDLE f;
#define MAKE(p) (f = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL), CloseHandle(f))
#define HAS(p) (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES)
    MAKE("C:\\nhan\\Kho\\Mot.Txt"); T("tên sai hoa thường", HAS("c:\\NHAN\\KHO\\MOT.TXT") && !HAS("C:\\nhan\\kho\\hai.txt")); MAKE("C:\\nhan\\kho\\Hai.Txt"); T("thấy ngay tệp vừa thêm", HAS("C:\\NHAN\\kho\\HAI.txt"));
    MoveFileA("C:\\nhan\\kho\\hai.txt", "C:\\nhan\\kho\\Ba.Txt"); T("thấy ngay việc đổi tên", !HAS("C:\\nhan\\KHO\\hai.txt") && HAS("C:\\nhan\\KHO\\BA.TXT")); DeleteFileA("C:\\nhan\\KHO\\ba.txt"); T("thấy ngay việc xóa", !HAS("C:\\nhan\\KHO\\Ba.txt") && !HAS("C:\\nhan\\Kho\\Ba.Txt"));
    WIN32_FIND_DATAA d; f = FindFirstFileA("C:\\nhan\\kho\\MOT.TXT", &d); T("FindFirstFile đúng một tên, trả tên thật", f != INVALID_HANDLE_VALUE && !strcmp(d.cFileName, "Mot.Txt") && !FindNextFileA(f, &d)); FindClose(f);
    system("cmd /c copy C:\\nhan\\kho\\mot.txt C:\\nhan\\kho\\Bon.Txt > nul"); T("thấy tệp do tiến trình khác tạo", HAS("C:\\nhan\\KHO\\BON.txt")); system("cmd /c del C:\\nhan\\kho\\bon.txt"); T("thấy tệp do tiến trình khác xóa", !HAS("C:\\nhan\\kho\\bon.TXT"));
    f = CreateFileA("C:\\nhan\\kho\\MOT.txt", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); FAILS("chia sẻ vẫn bị chặn", CreateFileA("C:\\nhan\\Kho\\Mot.Txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE, ERROR_SHARING_VIOLATION); CloseHandle(f);
    DeleteFileA("C:\\nhan\\kho\\mot.txt"); RemoveDirectoryA("C:\\nhan\\kho"); T("dọn", RemoveDirectoryA("C:\\NHAN"));

    typedef struct { ULONG s[4], n[2]; UCHAR b[64], digest[16]; } MD4C; MD4C md; GET("advapi32", void, MD4Init, (MD4C *)); GET("advapi32", void, MD4Update, (MD4C *, const void *, UINT)); GET("advapi32", void, MD4Final, (MD4C *));
    MD4Init_p(&md); MD4Update_p(&md, "abc", 3); MD4Final_p(&md); T("MD4 của \"abc\"", !memcmp(md.digest, "\xa4\x48\x01\x7a\xaf\x21\xd8\x52\x5f\xc1\x0a\xe8\x7a\xa6\x72\x9d", 16));
    ULONG sha[32]; UCHAR hash[20]; GET("ntdll", void, A_SHAInit, (void *)); GET("ntdll", void, A_SHAUpdate, (void *, const void *, UINT)); GET("ntdll", void, A_SHAFinal, (void *, void *)); A_SHAInit_p(sha); A_SHAUpdate_p(sha, "abc", 3); A_SHAFinal_p(sha, hash); T("SHA-1 của \"abc\"", !memcmp(hash, "\xa9\x99\x3e\x36\x47\x06\x81\x6a\xba\x3e\x25\x71\x78\x50\xc2\x6c\x9c\xd0\xd8\x9d", 20));
    struct { ULONG n, max; void *p; } da = { 9, 9, hash }, ke = { 3, 3, "Key" }; memcpy(hash, "Plaintext", 9); GET("advapi32", NTSTATUS, SystemFunction032, (void *, void *)); SystemFunction032_p(&da, &ke); T("RC4", !memcmp(hash, "\xBB\xF3\x16\xE8\xD9\x40\xAF\x0A\xD3", 9));
    GET("ntdll", DWORD64, RtlCrc64, (const void *, SIZE_T, DWORD64)); T("CRC-64", RtlCrc64_p("123456789", 9, 0) == 0xAE8B14860A799888ull);
    char tab[80]; GET("ntdll", void, RtlInitializeGenericTable, (void *, void *, void *, void *, void *)); GET("ntdll", void *, RtlInsertElementGenericTable, (void *, void *, ULONG, BOOLEAN *)); GET("ntdll", void *, RtlEnumerateGenericTableWithoutSplaying, (void *, void **)); GET("ntdll", BOOLEAN, RtlDeleteElementGenericTable, (void *, void *)); GET("ntdll", ULONG, RtlNumberGenericTableElements, (void *)); GET("ntdll", void *, RtlLookupElementGenericTable, (void *, void *));
    RtlInitializeGenericTable_p(tab, gen_cmp, gen_alloc, gen_free, NULL); for (int i = 0; i < 500; i++) { int k = i * 37 % 500; BOOLEAN fresh; RtlInsertElementGenericTable_p(tab, &k, 4, &fresh); } for (int k = 0; k < 500; k += 2) RtlDeleteElementGenericTable_p(tab, &k); void *at = NULL; int last = -1, order = 1, count = 0; for (int *p; (p = RtlEnumerateGenericTableWithoutSplaying_p(tab, &at)); count++) { order &= *p > last && (*p & 1); last = *p; }
    int k3 = 77, k4 = 78; T("bảng chung: thêm 500, xóa 250, duyệt theo thứ tự", order && count == 250 && RtlNumberGenericTableElements_p(tab) == 250 && RtlLookupElementGenericTable_p(tab, &k3) && !RtlLookupElementGenericTable_p(tab, &k4));
    struct { ULONG64 n, *b; } bm; ULONG64 bits[3] = { 0 }; GET("ntdll", void, RtlInitializeBitMapEx, (void *, ULONG64 *, ULONG64)); GET("ntdll", ULONG64, RtlFindClearBitsAndSetEx, (void *, ULONG64, ULONG64)); GET("ntdll", ULONG64, RtlNumberOfSetBitsEx, (void *)); RtlInitializeBitMapEx_p(&bm, bits, 150); T("bản đồ bit 64", RtlFindClearBitsAndSetEx_p(&bm, 70, 0) == 0 && RtlFindClearBitsAndSetEx_p(&bm, 70, 0) == 70 && RtlFindClearBitsAndSetEx_p(&bm, 70, 0) == ~0ull && RtlNumberOfSetBitsEx_p(&bm) == 140);
    typedef struct { USHORT len, max; WCHAR *p; } US_; US_ ex = { 10, 12, L"*.TXT" }, nm = { 14, 16, L"abc.txt" }; GET("ntdll", BOOLEAN, RtlIsNameInExpression, (US_ *, US_ *, BOOLEAN, void *)); T("RtlIsNameInExpression", RtlIsNameInExpression_p(&ex, &nm, TRUE, NULL) && !RtlIsNameInExpression_p(&ex, &nm, FALSE, NULL));
    SYSTEMTIME st = { 2026, 12, 4, 24, 9, 5, 7, 0 }, s2; char tm[64]; GET("wininet", BOOL, InternetTimeFromSystemTimeA, (const SYSTEMTIME *, DWORD, char *, DWORD)); GET("wininet", BOOL, InternetTimeToSystemTimeA, (const char *, SYSTEMTIME *, DWORD)); T("giờ của HTTP", InternetTimeFromSystemTimeA_p(&st, 0, tm, 64) && !strcmp(tm, "Thu, 24 Dec 2026 09:05:07 GMT") && InternetTimeToSystemTimeA_p(tm, &s2, 0) && !memcmp(&st, &s2, 14));
    BYTE len = 0; ULONG mask = 0; GET("iphlpapi", DWORD, ConvertIpv4MaskToLength, (ULONG, BYTE *)); GET("iphlpapi", DWORD, ConvertLengthToIpv4Mask, (ULONG, ULONG *)); T("mặt nạ mạng", !ConvertLengthToIpv4Mask_p(20, &mask) && mask == 0x00f0ffff && !ConvertIpv4MaskToLength_p(mask, &len) && len == 20 && ConvertIpv4MaskToLength_p(0x00ff00ff, &len) == 87);
    GET("kernel32", HANDLE, CreateFileTransactedA, (LPCSTR, DWORD, DWORD, void *, DWORD, DWORD, HANDLE, HANDLE, USHORT *, void *)); f = CreateFileTransactedA_p("C:\\gd.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL, NULL, NULL, NULL); T("CreateFileTransactedA", f != INVALID_HANDLE_VALUE); CloseHandle(f);
    GET("ucrtbase", void *, _o_malloc, (size_t));
    size_t (__cdecl *strlen_p)(const char *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "strlen");
    T("có strlen", strlen_p);
    GET("setupapi", DWORD, CM_Locate_DevNodeA, (DWORD *, char *, ULONG)); T("tên khác của cùng một hàm", strlen_p && strlen_p("bốn") == strlen("bốn"));
    // hai sự kiện cùng tên qua ntdll và kernel32 là một
    WCHAR event_name[] = L"nhan-su-kien1";
    US en = { sizeof event_name - sizeof(WCHAR), sizeof event_name, event_name };
    OA oa = { sizeof oa, NULL, &en, 0x40, NULL, NULL };
    struct { HANDLE h; DWORD guard; } e1 = { NULL, 0x12345678 }, e3 = { NULL, 0xabcdef01 };
    struct { LONG value; DWORD guard; } prev = { -1, 0x87654321 };
    GET("ntdll", NTSTATUS, NtCreateEvent, (HANDLE *, ACCESS_MASK, OA *, int, BOOLEAN));
    GET("ntdll", NTSTATUS, NtSetEvent, (HANDLE, LONG *));
    if (NtCreateEvent_p && NtSetEvent_p) {
        T("NtCreateEvent có tên", NtCreateEvent_p(&e1.h, EVENT_ALL_ACCESS, &oa, 1, 0) >= 0 && e1.h && e1.guard == 0x12345678);
        HANDLE e2 = OpenEventW(EVENT_ALL_ACCESS, FALSE, event_name);
        T("OpenEventW cùng tên", e2);
        T("NtSetEvent không lấy trạng thái", !NtSetEvent_p(e1.h, NULL));
        T("sự kiện tự đặt lại", WaitForSingleObject(e2, 0) == WAIT_OBJECT_0 && WaitForSingleObject(e1.h, 0) == WAIT_TIMEOUT);
        T("NtSetEvent ghi một LONG", !NtSetEvent_p(e1.h, &prev.value) && !prev.value && prev.guard == 0x87654321);
        T("tạo lần hai: đã có sẵn", NtCreateEvent_p(&e3.h, EVENT_ALL_ACCESS, &oa, 1, 0) == 0x40000000 && e3.h && e3.guard == 0xabcdef01);
        if (e3.h) CloseHandle(e3.h);
        if (e2) CloseHandle(e2);
        if (e1.h) CloseHandle(e1.h);
    }
    GET("ntdll", NTSTATUS, ZwOpenProcessToken, (HANDLE, ACCESS_MASK, HANDLE *));
    struct { HANDLE h; DWORD guard; } tok = { NULL, 0x78563412 };
    T("ZwOpenProcessToken ghi đúng một HANDLE ở đối số thứ ba", ZwOpenProcessToken_p &&
        !ZwOpenProcessToken_p(GetCurrentProcess(), TOKEN_QUERY, &tok.h) && tok.h && tok.guard == 0x78563412);
    if (tok.h) CloseHandle(tok.h);
    // trình bắt lỗi: tệp dump
    GET("dbghelp", BOOL, MiniDumpWriteDump, (HANDLE, DWORD, HANDLE, int, void *, void *, void *)); f = CreateFileA("C:\\loi.dmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL); T("MiniDumpWriteDump", MiniDumpWriteDump_p(GetCurrentProcess(), GetCurrentProcessId(), f, 0, NULL, NULL, NULL));
    DWORD hd[8] = { 0 }, got; SetFilePointer(f, 0, NULL, FILE_BEGIN); ReadFile(f, hd, 32, &got, NULL); T("tệp dump có chữ ký và luồng dữ liệu", hd[0] == 0x504d444d && hd[2] >= 4 && GetFileSize(f, NULL) > 2000); CloseHandle(f);
    int seen = 0; GET("dbghelp", BOOL, EnumerateLoadedModulesEx, (HANDLE, void *, void *)); T("EnumerateLoadedModules", EnumerateLoadedModulesEx_p(GetCurrentProcess(), mod_seen, &seen) && seen > 3);
}

static void state_apis(void) {
    SetFileApisToOEM();
    T("AreFileApisANSI sau OEM", !AreFileApisANSI());
    SetFileApisToANSI();
    T("AreFileApisANSI sau ANSI", AreFileApisANSI());
    T("ACP và OEM của engine", GetACP() == CP_UTF8 && GetOEMCP() == CP_UTF8);
    T("không có debugger", !IsDebuggerPresent());
    ULONG mode = 2;
    T("HeapSetInformation LFH", HeapSetInformation(GetProcessHeap(), HeapCompatibilityInformation, &mode, sizeof mode));
    FAILS("HeapSetInformation thiếu dữ liệu", HeapSetInformation(GetProcessHeap(), HeapCompatibilityInformation, NULL, 0), ERROR_INVALID_PARAMETER);
    GET("kernelbase", void *, VirtualAlloc2, (HANDLE, void *, SIZE_T, DWORD, DWORD, void *, ULONG));
    void *page = VirtualAlloc2_p ? VirtualAlloc2_p(NULL, NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE, NULL, 0) : NULL;
    T("VirtualAlloc2 cấp trang", page != NULL);
    if (page) {
        FAILS("VirtualUnlock chưa khóa", VirtualUnlock(page, 1), ERROR_NOT_LOCKED);
        if (VirtualLock(page, 1)) {
            T("VirtualUnlock cùng trang", VirtualUnlock((char *)page + 10, 1));
            FAILS("VirtualUnlock lần hai", VirtualUnlock(page, 1), ERROR_NOT_LOCKED);
        } else T("hạn mức khóa của máy", GetLastError() == ERROR_WORKING_SET_QUOTA);
        VirtualFree(page, 0, MEM_RELEASE);
    }
    char bytes[40]; WCHAR text7[16];
    int n = WideCharToMultiByte(CP_UTF7, 0, L"+\u00e9\u0111\u3042", -1, bytes, sizeof bytes, NULL, NULL);
    T("UTF-7 hai chiều", n > 0 && MultiByteToWideChar(CP_UTF7, 0, bytes, n, text7, 16) == 5 && !lstrcmpW(text7, L"+\u00e9\u0111\u3042"));
    BOOL used = FALSE;
    T("WC_NO_BEST_FIT_CHARS", WideCharToMultiByte(932, WC_NO_BEST_FIT_CHARS, L"\u00e9", 1, bytes, sizeof bytes, NULL, &used) == 1 && used && bytes[0] == '?');
    DWORD pid;
    FAILS("AllocConsole khi đã gắn", AllocConsole(), ERROR_ACCESS_DENIED);
    T("FreeConsole", FreeConsole() && !GetConsoleWindow() && !GetConsoleProcessList(&pid, 1));
    T("AllocConsole gắn lại", AllocConsole() && GetConsoleProcessList(&pid, 1) == 1 && pid == GetCurrentProcessId());
}
static void event_apis(void) {
    HANDLE a = RegisterEventSourceW(NULL, L"VigilTest"), b = RegisterEventSourceW(NULL, L"VigilTest");
    LPCWSTR text[] = { L"thử" };
    T("RegisterEventSourceW độc lập", a && b && a != b);
    T("ReportEventW", ReportEventW(a, EVENTLOG_INFORMATION_TYPE, 0, 7, NULL, 1, 0, text, NULL));
    T("DeregisterEventSource", DeregisterEventSource(a) && !DeregisterEventSource(a));
    FAILS("ReportEventW nguồn đã đóng", ReportEventW(a, 1, 0, 0, NULL, 0, 0, NULL, NULL), ERROR_INVALID_HANDLE);
    T("nguồn còn lại", DeregisterEventSource(b));
    GET("advapi32", ULONG, EventRegister, (const GUID *, void *, void *, ULONGLONG *));
    GET("advapi32", ULONG, EventSetInformation, (ULONGLONG, ULONG, void *, ULONG));
    GET("advapi32", ULONG, EventWriteTransfer, (ULONGLONG, void *, const GUID *, const GUID *, ULONG, void *));
    GET("advapi32", ULONG, EventUnregister, (ULONGLONG));
    T("xuất ETW", EventRegister_p && EventSetInformation_p && EventWriteTransfer_p && EventUnregister_p);
    if (!EventRegister_p || !EventSetInformation_p || !EventWriteTransfer_p || !EventUnregister_p) return;
    GUID id = { 0x5647, 0, 0, { 0 } }; ULONGLONG reg = 0, desc[2] = { 1, 0 };
    BYTE traits[] = { 4, 0, 'V', 0 };
    T("ETW đăng ký", !EventRegister_p(&id, NULL, NULL, &reg) && reg);
    T("EventSetInformation", !EventSetInformation_p(reg, 2, traits, 4) && EventSetInformation_p(reg, 2, traits, 3) == ERROR_INVALID_PARAMETER);
    T("EventWriteTransfer", !EventWriteTransfer_p(reg, desc, NULL, NULL, 0, NULL));
    T("EventUnregister", !EventUnregister_p(reg) && EventWriteTransfer_p(reg, desc, NULL, NULL, 0, NULL) == ERROR_INVALID_HANDLE);
}
int main(void) {
    state_apis(); event_apis();
    memory(); clocks(); environment(); text(); registry(); registry2(); others(); shell(); native(); native2(); loader(); more();
    printf("sys: %d phép thử, %d sai\n", total, bad); return bad;
}
