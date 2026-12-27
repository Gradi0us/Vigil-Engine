// Chạy trong ổ C: thử nghiệm của Vigil.
#define _WIN32_MSI 500
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include "../tests/msi_sample.h"
static int total, bad;
#define T(x)                                                                                                         \
    do {                                                                                                             \
        total++;                                                                                                     \
        if (!(x)) {                                                                                                  \
            printf("SAI dòng %d: %s\n", __LINE__, #x);                                                               \
            bad++;                                                                                                   \
        }                                                                                                            \
    } while (0)
static Octet bytes[65536];
static const char key[] = "Software\\VigilG4Test";
static const char uninstall[] = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" SAMPLE_CODE;
static int machine_value(const char *path, const char *name, REGSAM view, const char *expected) {
    HKEY h;
    char buf[128] = {0};
    DWORD n = sizeof buf;
    LONG e = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | view, &h);
    if (!e) {
        e = RegGetValueA(h, NULL, name, RRF_RT_REG_SZ, NULL, buf, &n);
        RegCloseKey(h);
    }
    return expected ? !e && !strcmp(buf, expected) : e == ERROR_FILE_NOT_FOUND;
}
static int content(const char *path, const char *wanted) {
    char buf[32] = {0};
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return n == strlen(wanted) && !memcmp(buf, wanted, n);
}
static int save(const char *path, const void *p, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    int ok = fwrite(p, 1, n, f) == n;
    return !fclose(f) && ok;
}
static int value(const char *expected) {
    char buf[128] = {0};
    DWORD n = sizeof buf;
    LONG e = RegGetValueA(HKEY_CURRENT_USER, key, "Test", RRF_RT_REG_SZ, NULL, buf, &n);
    return expected ? !e && !strcmp(buf, expected) : e == ERROR_FILE_NOT_FOUND;
}
static int missing(const char *path) { return GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES; }
static DWORD execute(const char *mode, const char *path) {
    char line[2048];
    snprintf(line, sizeof line, "msiexec.exe /%s \"%s\" /qn", mode, path);
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return 1;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 30000) == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}
static void sql(const char *path) {
    MSIHANDLE db = 0, view = 0, row = 0, param = MsiCreateRecord(1);
    T(!MsiOpenDatabaseA(path, MSIDBOPEN_TRANSACT, &db));
    T(!MsiRecordSetStringW(param, 1, L"ProductName"));
    T(!MsiDatabaseOpenViewA(db, "SELECT Value FROM Property WHERE Property = ? ORDER BY Value", &view));
    T(!MsiViewExecute(view, param));
    T(!MsiViewFetch(view, &row));
    char text[64];
    DWORD n = sizeof text;
    T(!MsiRecordGetStringA(row, 1, text, &n) && !strcmp(text, "Vigil G4"));
    MsiCloseHandle(row);
    T(MsiViewFetch(view, &row) == ERROR_NO_MORE_ITEMS);
    MsiCloseHandle(view);
    MsiCloseHandle(param);
    const char *queries[] = {"INSERT INTO Property (Property,Value) VALUES ('X','one')",
                             "UPDATE Property SET Value='two' WHERE Property='X'",
                             "DELETE FROM Property WHERE Property='X' AND (Value='two' OR Value='three')",
                             "SELECT File.FileName FROM File,Component WHERE File.Component_ = Component.Component",
                             "SELECT Data FROM _Streams WHERE Name = 'data.cab'"};
    for (int i = 0; i < 5; i++) {
        view = 0;
        T(!MsiDatabaseOpenViewA(db, queries[i], &view));
        T(!MsiViewExecute(view, 0));
        if (i >= 3) {
            T(!MsiViewFetch(view, &row));
            n = 4;
            if (i == 4)
                T(!MsiRecordReadStream(row, 1, text, &n) && n == 4 && !memcmp(text, "MSCF", 4));
            else {
                n = sizeof text;
                T(!MsiRecordGetStringA(row, 1, text, &n) && !strcmp(text, "test.txt"));
            }
            MsiCloseHandle(row);
        }
        MsiCloseHandle(view);
    }
    MsiCloseHandle(db);
}
int main(void) {
    char temp[MAX_PATH], path[512], file[512], link[512], dir[512];
    if (!GetTempPathA(sizeof temp, temp))
        return 1;
    snprintf(path, sizeof path, "%sVigilG4-%lu.msi", temp, GetCurrentProcessId());
    snprintf(dir, sizeof dir, "%sVigilG4Test", temp);
    snprintf(file, sizeof file, "%sVigilG4Test\\test.txt", temp);
    snprintf(link, sizeof link, "%sVigilG4Test\\Test.lnk", temp);
    if (!missing(dir) || !value(NULL))
        return 1;
    size_t n = sample(bytes, 512);
    T(save(path, bytes, n));
    sql(path);
    MSIHANDLE db=0;
    T(!MsiOpenDatabaseA(path,MSIDBOPEN_TRANSACT,&db));
    T(MsiDatabaseApplyTransformA(db,path,0)==ERROR_INSTALL_TRANSFORM_FAILURE);
    MsiCloseHandle(db);
    MSIHANDLE session=0;
    T(!MsiOpenPackageA(path,&session));
    T(!MsiDoActionA(session,"FindRelatedProducts"));
    T(!MsiSetPropertyA(session,"PIDKEY","ABC-123"));
    T(!MsiDoActionA(session,"ValidateProductID"));
    char pid[32];
    DWORD cap = sizeof pid;
    T(!MsiGetPropertyA(session,"ProductID",pid,&cap) && !strcmp(pid,"ABC-123"));
    T(!MsiDoActionA(session,"MigrateFeatureStates"));
    T(!MsiDoActionA(session,"InstallInitialize"));
    T(!MsiDoActionA(session,"InstallExecute"));
    T(!MsiDoActionA(session,"InstallFinalize"));
    MsiCloseHandle(session);
    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    T(MsiInstallProductA(path, "FAIL=1") == 1603);
    T(missing(file) && missing(link) && missing(dir) && value(NULL));
    T(MsiQueryProductStateA(SAMPLE_CODE) == INSTALLSTATE_UNKNOWN);
    T(machine_value(key, "Test", KEY_WOW64_32KEY, NULL));
    T(!MsiInstallProductA(path, "USERNAME=TestUser"));
    T(machine_value(uninstall, "RegOwner", 0, sizeof(void *) == 4 ? "TestUser" : NULL));
    T(machine_value(uninstall, "RegOwner", KEY_WOW64_32KEY, "TestUser"));
    T(machine_value(uninstall, "RegOwner", KEY_WOW64_64KEY, NULL));
    T(machine_value(key, "Test", KEY_WOW64_32KEY, "Vigil G4"));
    T(machine_value(key, "Test", KEY_WOW64_64KEY, NULL));
    cap = sizeof pid;
    T(!MsiGetProductInfoA(SAMPLE_CODE, "InstalledProductName", pid, &cap) && !strcmp(pid, "Vigil G4"));
    T(content(file, "hello"));
    T(value("Vigil G4"));
    T(MsiQueryProductStateA(SAMPLE_CODE) == INSTALLSTATE_DEFAULT);
    FILE *f = fopen(link, "rb");
    T(f != NULL);
    if (f) {
        n = fread(bytes, 1, sizeof bytes, f);
        fclose(f);
        T(n > 121 + strlen(file) && bytes[0] == 76 && (bytes[20] & 2) && bytes[80] == 28 &&
          !memcmp(bytes + 121, file, strlen(file) + 1));
    }
    T(save(file, "old", 3));
    T(!RegSetKeyValueA(HKEY_CURRENT_USER, key, "Test", REG_SZ, "old", 4));
    T(MsiInstallProductA(path, "FAIL=1") == 1603);
    T(content(file, "old") && value("old") && !missing(link));
    T(execute("f", path) == 0);
    T(content(file, "hello"));
    T(machine_value(key, "Test", KEY_WOW64_32KEY, "Vigil G4"));
    T(machine_value(key, "Test", KEY_WOW64_64KEY, NULL));
    T(DeleteFileA(path));
    T(execute("x", SAMPLE_CODE) == 0);
    T(missing(file) && missing(link) && missing(dir) && value(NULL));
    T(machine_value(key, "Test", KEY_WOW64_32KEY, NULL));
    T(machine_value(uninstall, "RegOwner", KEY_WOW64_32KEY, NULL));
    T(MsiQueryProductStateA(SAMPLE_CODE) == INSTALLSTATE_UNKNOWN);
    T(execute("x", SAMPLE_CODE) == 1605);
    printf("msi: %d phép thử, %d sai\n", total, bad);
    return !!bad;
}
