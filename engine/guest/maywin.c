#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int errors;
#define CHECK(x) do { if (!(x)) { printf("SAI %d %s\n", __LINE__, #x); errors++; } } while (0)
#define NTV L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
#define CONTROL L"SYSTEM\\CurrentControlSet\\Control\\"
#define VC L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\"
#define DX L"SOFTWARE\\Microsoft\\DirectX"

static DWORD number(const WCHAR *key, const WCHAR *name, REGSAM view) {
    HKEY h;
    DWORD v = 0, size = sizeof v, type;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | view, &h)) return MAXDWORD;
    LONG rc = RegQueryValueExW(h, name, NULL, &type, (BYTE *)&v, &size);
    RegCloseKey(h);
    return !rc && type == REG_DWORD && size == sizeof v ? v : MAXDWORD;
}

static BOOL matches(HKEY root, const WCHAR *key, const WCHAR *name, const WCHAR *expected, REGSAM view) {
    HKEY h;
    WCHAR value[260] = {0};
    DWORD type, size = sizeof value;
    if (RegOpenKeyExW(root, key, 0, KEY_QUERY_VALUE | view, &h)) return FALSE;
    LONG rc = RegQueryValueExW(h, name, NULL, &type, (BYTE *)value, &size);
    RegCloseKey(h);
    return !rc && type == REG_SZ && !wcscmp(value, expected);
}

static void dll(const WCHAR *path, WORD machine, DWORD ms, DWORD ls) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h == INVALID_HANDLE_VALUE) return;
    IMAGE_DOS_HEADER dos;
    DWORD n, sig;
    IMAGE_FILE_HEADER header;
    CHECK(ReadFile(h, &dos, sizeof dos, &n, NULL) && n == sizeof dos && dos.e_magic == IMAGE_DOS_SIGNATURE &&
          SetFilePointer(h, dos.e_lfanew, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
          ReadFile(h, &sig, sizeof sig, &n, NULL) && sig == IMAGE_NT_SIGNATURE &&
          ReadFile(h, &header, sizeof header, &n, NULL) && n == sizeof header && header.Machine == machine);
    CloseHandle(h);
    BYTE data[8192];
    VS_FIXEDFILEINFO *v = NULL;
    UINT len;
    DWORD size = GetFileVersionInfoSizeW(path, NULL);
    CHECK(size && size <= sizeof data && GetFileVersionInfoW(path, 0, size, data) &&
          VerQueryValueW(data, L"\\", (void **)&v, &len) && len == sizeof *v &&
          v->dwFileVersionMS == ms && v->dwProductVersionMS == ms &&
          v->dwFileVersionLS == ls && v->dwProductVersionLS == ls);
}

static void versions(int target) {
    OSVERSIONINFOEXW os = {.dwOSVersionInfoSize = sizeof os}, app = os;
    typedef LONG (WINAPI *Get)(OSVERSIONINFOW *);
    typedef LONG (WINAPI *Verify)(OSVERSIONINFOEXW *, DWORD, DWORDLONG);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    Get get = (Get)(void *)GetProcAddress(nt, "RtlGetVersion");
    Verify verify = (Verify)(void *)GetProcAddress(nt, "RtlVerifyVersionInfo");
    CHECK(get && !get((OSVERSIONINFOW *)&os));
    const volatile DWORD *shared = (const volatile DWORD *)0x7ffe0000;
    CHECK(os.dwMajorVersion == 10 && os.dwMinorVersion == 0 && os.dwBuildNumber == 19045);
    CHECK(shared[0x260/4] == os.dwBuildNumber && shared[0x26c/4] == os.dwMajorVersion &&
          shared[0x270/4] == os.dwMinorVersion);
    CHECK(number(NTV, L"CurrentMajorVersionNumber", 0) == os.dwMajorVersion);
    CHECK(number(NTV, L"CurrentMinorVersionNumber", 0) == os.dwMinorVersion);
    CHECK(matches(HKEY_LOCAL_MACHINE, NTV, L"CurrentBuild", L"19045", 0));
    CHECK(matches(HKEY_LOCAL_MACHINE, NTV, L"CurrentBuildNumber", L"19045", 0));
    DWORD ubr = number(NTV, L"UBR", 0);
    CHECK(ubr == 5011);
    DWORD ms = MAKELONG(os.dwMinorVersion, os.dwMajorVersion), ls = MAKELONG(ubr, os.dwBuildNumber);
    dll(L"C:\\Windows\\System32\\kernel32.dll", IMAGE_FILE_MACHINE_AMD64, ms, ls);
    dll(L"C:\\Windows\\System32\\ntdll.dll", IMAGE_FILE_MACHINE_AMD64, ms, ls);
    dll(L"C:\\Windows\\SysWOW64\\kernel32.dll", IMAGE_FILE_MACHINE_I386, ms, ls);
    dll(L"C:\\Windows\\SysWOW64\\ntdll.dll", IMAGE_FILE_MACHINE_I386, ms, ls);
    // Cố ý kiểm tra hai API cũ trên EXE không có manifest.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
    CHECK(GetVersionExW((OSVERSIONINFOW *)&app));
    CHECK(app.dwMajorVersion == (target == 10 ? 10u : 6u) &&
          app.dwMinorVersion == (target == 10 ? 0u : target == 81 ? 3u : 2u) &&
          app.dwBuildNumber == (target == 10 ? os.dwBuildNumber : target == 81 ? 9600u : 9200u));
    CHECK(GetVersion() == (DWORD)MAKELONG(MAKEWORD(app.dwMajorVersion, app.dwMinorVersion), app.dwBuildNumber));
#ifdef __clang__
#pragma clang diagnostic pop
#endif
    DWORD flags = VER_MAJORVERSION | VER_MINORVERSION | VER_BUILDNUMBER;
    DWORDLONG mask = VerSetConditionMask(0, VER_MAJORVERSION, VER_EQUAL);
    mask = VerSetConditionMask(mask, VER_MINORVERSION, VER_EQUAL);
    mask = VerSetConditionMask(mask, VER_BUILDNUMBER, VER_EQUAL);
    CHECK(VerifyVersionInfoW(&app, flags, mask));
    CHECK(verify && !verify(&os, flags, mask));
    CHECK(!!VerifyVersionInfoW(&os, flags, mask) == (target == 10));
    if (target != 10) CHECK(GetLastError() == ERROR_OLD_WIN_VERSION);
}

static void folder(const GUID *id, int csidl, const WCHAR *env) {
    WCHAR *path = NULL, old[MAX_PATH], var[MAX_PATH];
    CHECK(SHGetKnownFolderPath(id, 0, NULL, &path) == S_OK && path);
    if (!path) return;
    DWORD attr = GetFileAttributesW(path);
    CHECK(attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY));
    if (csidl >= 0) CHECK(SHGetFolderPathW(NULL, csidl, NULL, 0, old) == S_OK && !lstrcmpiW(old, path));
    if (env) CHECK(GetEnvironmentVariableW(env, var, MAX_PATH) && !lstrcmpiW(var, path));
    CoTaskMemFree(path);
}

static int families;
static int CALLBACK family(const LOGFONTW *font, const TEXTMETRICW *tm, DWORD type, LPARAM key) {
    (void)tm;
    if (type & TRUETYPE_FONTTYPE) {
        WCHAR name[64], file[1024];
        DWORD size = sizeof file, kind;
        wcscpy(name, font->lfFaceName);
        wcscat(name, L" (TrueType)");
        CHECK(!RegQueryValueExW((HKEY)key, name, NULL, &kind, (BYTE *)file, &size) &&
              kind == REG_SZ && size >= 4 && file[0]);
        families++;
    }
    return 1;
}

static void regional(void) {
    WCHAR user[LOCALE_NAME_MAX_LENGTH], system[LOCALE_NAME_MAX_LENGTH];
    CHECK(GetUserDefaultLocaleName(user, LOCALE_NAME_MAX_LENGTH) &&
          GetSystemDefaultLocaleName(system, LOCALE_NAME_MAX_LENGTH) && !wcscmp(user, system) &&
          matches(HKEY_CURRENT_USER, L"Control Panel\\International", L"LocaleName", user, 0));
    CHECK(GetUserDefaultLangID() == 0x409 && GetSystemDefaultLangID() == 0x409 &&
          matches(HKEY_LOCAL_MACHINE, CONTROL L"Nls\\Language", L"Default", L"0409", 0));
    DYNAMIC_TIME_ZONE_INFORMATION zone = {0};
    TIME_ZONE_INFORMATION local = {0};
    CHECK(GetDynamicTimeZoneInformation(&zone) != TIME_ZONE_ID_INVALID &&
          GetTimeZoneInformation(&local) != TIME_ZONE_ID_INVALID && zone.Bias == local.Bias);
    CHECK(number(CONTROL L"TimeZoneInformation", L"Bias", 0) == (DWORD)local.Bias);
    CHECK(*(const volatile LONGLONG *)0x7ffe0020 == (LONGLONG)local.Bias * 600000000);
    CHECK(matches(HKEY_LOCAL_MACHINE, CONTROL L"TimeZoneInformation", L"TimeZoneKeyName", zone.TimeZoneKeyName, 0));
    HKEY key = NULL;
    CHECK(!RegOpenKeyExW(HKEY_LOCAL_MACHINE, NTV L"\\Fonts", 0, KEY_QUERY_VALUE, &key));
    if (key) {
        LOGFONTW lf = {.lfCharSet = DEFAULT_CHARSET};
        HDC dc = GetDC(NULL);
        EnumFontFamiliesExW(dc, &lf, family, (LPARAM)key, 0);
        ReleaseDC(NULL, dc);
        RegCloseKey(key);
        CHECK(families > 0);
    }
}

int main(int argc, char **argv) {
    BOOL disabled = argc > 1 && !strcmp(argv[1], "off");
    CHECK(number(VC L"x64", L"Installed", KEY_WOW64_64KEY) == (disabled ? MAXDWORD : 1u));
    CHECK(number(VC L"x86", L"Installed", KEY_WOW64_32KEY) == MAXDWORD);
    CHECK(number(VC L"x86", L"Installed", KEY_WOW64_64KEY) == MAXDWORD);
    CHECK(matches(HKEY_LOCAL_MACHINE, DX, L"Version", L"4.09.00.0904", KEY_WOW64_64KEY) == !disabled);
    CHECK(matches(HKEY_LOCAL_MACHINE, DX, L"Version", L"4.09.00.0904", KEY_WOW64_32KEY) == !disabled);
    if (!disabled) {
        versions(argc > 1 ? atoi(argv[1]) : 8);
        folder(&FOLDERID_Profile, CSIDL_PROFILE, L"USERPROFILE");
        folder(&FOLDERID_RoamingAppData, CSIDL_APPDATA, L"APPDATA");
        folder(&FOLDERID_LocalAppData, CSIDL_LOCAL_APPDATA, L"LOCALAPPDATA");
        folder(&FOLDERID_ProgramData, CSIDL_COMMON_APPDATA, L"ProgramData");
        folder(&FOLDERID_ProgramFiles, CSIDL_PROGRAM_FILES, L"ProgramFiles");
        folder(&FOLDERID_ProgramFilesX86, CSIDL_PROGRAM_FILESX86, L"ProgramFiles(x86)");
        folder(&FOLDERID_Windows, CSIDL_WINDOWS, L"SystemRoot");
        folder(&FOLDERID_System, CSIDL_SYSTEM, NULL);
        folder(&FOLDERID_SystemX86, CSIDL_SYSTEMX86, NULL);
        folder(&FOLDERID_CommonAdminTools, CSIDL_COMMON_ADMINTOOLS, NULL);
        folder(&FOLDERID_Public, -1, L"PUBLIC");
        folder(&FOLDERID_SavedGames, -1, NULL);
        CHECK(GetFileAttributesW(L"C:\\Windows\\System32\\msvcp140.dll") != INVALID_FILE_ATTRIBUTES);
        CHECK(GetFileAttributesW(L"C:\\Windows\\SysWOW64\\msvcp140.dll") == INVALID_FILE_ATTRIBUTES);
        CHECK(GetFileAttributesW(L"C:\\Windows\\SysWOW64\\ucrtbase.dll") != INVALID_FILE_ATTRIBUTES);
        CHECK(GetFileAttributesW(L"C:\\Windows\\System32\\windows.storage.dll") != INVALID_FILE_ATTRIBUTES);
        regional();
    }
    printf("maywin %d errors\n", errors);
    return errors != 0;
}
