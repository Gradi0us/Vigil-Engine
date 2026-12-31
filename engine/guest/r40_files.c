/* Build with tools/build_r40_files.cmd. Run in a writable scratch directory.
 * Only a newly created directory and file are owned by this test. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>

__declspec(dllimport) NTSTATUS NTAPI NtQueryInformationFile(
    HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, FILE_INFORMATION_CLASS);

static unsigned failures;
static void say(const char *s) {
    DWORD n = 0, done;
    while (s[n]) ++n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, n, &done, NULL);
}
#define CHECK(test) do { if (!(test)) { ++failures; say("FAIL " #test "\r\n"); } } while (0)

static void query(HANDLE h, int cls, void *out, ULONG bytes) {
    IO_STATUS_BLOCK io;
    NTSTATUS status = NtQueryInformationFile(h, &io, out, bytes, (FILE_INFORMATION_CLASS)cls);
    CHECK(status == 0 && io.Status == 0 && io.Information == bytes);
}

static void compare(HANDLE h, BOOL dir) {
    FILE_BASIC_INFO basic = {0}, nt = {0};
    FILE_STANDARD_INFO standard = {0}, native = {0};
    FILE_ATTRIBUTE_TAG_INFO tag = {0};
    IO_STATUS_BLOCK io;
    CHECK(GetFileInformationByHandleEx(h, FileBasicInfo, &basic, sizeof basic));
    CHECK(GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof standard));
    CHECK(NtQueryInformationFile(h, &io, &nt, sizeof nt - 1, (FILE_INFORMATION_CLASS)4)
          == (NTSTATUS)0xc0000004); /* STATUS_INFO_LENGTH_MISMATCH */
    query(h, 4, &nt, sizeof nt);
    query(h, 5, &native, sizeof native);
    query(h, 35, &tag, sizeof tag);
    CHECK(nt.CreationTime.QuadPart == basic.CreationTime.QuadPart);
    CHECK(nt.LastAccessTime.QuadPart == basic.LastAccessTime.QuadPart);
    CHECK(nt.LastWriteTime.QuadPart == basic.LastWriteTime.QuadPart);
    CHECK(nt.ChangeTime.QuadPart == basic.ChangeTime.QuadPart);
    CHECK(nt.FileAttributes == basic.FileAttributes && tag.FileAttributes == basic.FileAttributes);
    CHECK(tag.ReparseTag == 0);
    CHECK(native.AllocationSize.QuadPart == standard.AllocationSize.QuadPart);
    CHECK(native.EndOfFile.QuadPart == standard.EndOfFile.QuadPart);
    CHECK(native.EndOfFile.QuadPart == (dir ? 0 : 4));
    CHECK(native.NumberOfLinks == standard.NumberOfLinks);
    CHECK(native.Directory == dir && native.DeletePending == standard.DeletePending);
    if (!dir) CHECK(nt.LastAccessTime.QuadPart != nt.LastWriteTime.QuadPart);
}

void entry(void) {
    static const WCHAR folder[] = L"r40-files.tmp";
    static const WCHAR path[] = L"r40-files.tmp\\\x4fdd\x5b58.sav";
    const FILETIME access = {0, 0x01d50000}, write = {0, 0x01d70000};
    DWORD done;
    if (!CreateDirectoryW(folder, NULL)) {
        say("FAIL cannot reserve scratch directory\r\n");
        ExitProcess(2);
    }
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(file != INVALID_HANDLE_VALUE);
    if (file != INVALID_HANDLE_VALUE) {
        CHECK(WriteFile(file, "save", 4, &done, NULL) && done == 4);
        CHECK(SetFileTime(file, NULL, &access, &write));
        compare(file, FALSE);
        CHECK(CloseHandle(file));
        CHECK(DeleteFileW(path));
    }
    HANDLE dir = CreateFileW(folder, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE |
                             FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    CHECK(dir != INVALID_HANDLE_VALUE);
    if (dir != INVALID_HANDLE_VALUE) {
        compare(dir, TRUE);
        CHECK(CloseHandle(dir));
    }
    CHECK(RemoveDirectoryW(folder));
    say(failures ? "R40 FILES failed\r\n" : "R40 FILES ok basic standard tag file directory\r\n");
    ExitProcess(failures ? 1 : 0);
}
