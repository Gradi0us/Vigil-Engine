#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#define __USE_MINGW_ANSI_STDIO 0
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* No arguments. All writes use absolute paths inside a newly created directory. */
#define FOLDER L"Game Files \x0110\x1ed3 \x753b"
#define LEAF   L"Save \x0111\x1ea7u \x65e5.bin"
static const unsigned char sample[] = { 0x57, 0, 0x69, 0x6e, 0xff, 0x31, 0x31 };
static unsigned checks, failed;

static int check(int ok, int line, const char *what) {
    DWORD error = GetLastError();
    ++checks;
    if (!ok) {
        ++failed;
        printf("FAIL gspath line=%d err=%lu %s\n",line,error,what);
    }
    return ok;
}
#define CHECK(test) check(!!(test),__LINE__,#test)

static void current(const WCHAR *expected) {
    DWORD n = (DWORD)wcslen(expected);
    WCHAR buf[MAX_PATH] = {0};
    CHECK(GetCurrentDirectoryW(0,NULL)==n+1);
    CHECK(GetCurrentDirectoryW(n,buf)==n+1);
    buf[n] = L'#';
    CHECK(GetCurrentDirectoryW(n+1,buf)==n);
    CHECK(!memcmp(buf,expected,(n+1)*sizeof(WCHAR)));
}

static void full_at(const WCHAR *path, const WCHAR *expected, const WCHAR *leaf, int line) {
    DWORD n = (DWORD)wcslen(expected);
    WCHAR buf[MAX_PATH] = {0}, *part = NULL;
    /* A short-buffer size may include unresolved dot components on Windows.
       Check exact-fit sizes for canonical input, then normalize all variants. */
    if (path[0]!=L'.') {
        check(GetFullPathNameW(path,0,NULL,NULL)==n+1,line,"size query");
        check(GetFullPathNameW(path,n,buf,NULL)==n+1,line,"short buffer");
        check(GetFullPathNameW(path,n+1,buf,NULL)==n,line,"exact fit");
    }
    buf[n] = L'#';
    check(GetFullPathNameW(path,MAX_PATH,buf,&part)==n,line,"normalized size");
    check(!memcmp(buf,expected,(n+1)*sizeof(WCHAR)),line,"normalized content");
    check(part==buf+n-wcslen(leaf),line,"file part pointer");
}
#define full(p,e,l) full_at(p,e,l,__LINE__)

static void read_back(const WCHAR *path) {
    unsigned char data[sizeof(sample)+1] = {0};
    DWORD bytes = 0;
    HANDLE f = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if (!CHECK(f!=INVALID_HANDLE_VALUE)) return;
    CHECK(ReadFile(f,data,sizeof(data),&bytes,NULL));
    CHECK(bytes==sizeof(sample) && !memcmp(data,sample,sizeof(sample)));
    CHECK(CloseHandle(f));
}

static void run(void) {
    WCHAR saved[MAX_PATH], root[MAX_PATH], dir[MAX_PATH], file[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH,saved);
    if (!CHECK(n>0 && n<MAX_PATH)) return;
    n = GetTempPathW(MAX_PATH,root);
    if (!CHECK(n>0 && n<MAX_PATH && root[n-1]==L'\\')) return;
    if (!CHECK(n+32+wcslen(FOLDER)+wcslen(LEAF)+2<MAX_PATH)) return;

    /* Refuse to reuse an existing directory even if the PID has been recycled. */
    if (!CHECK(swprintf(root+n,32,L"Vig Path %08lx %08lx",GetCurrentProcessId(),GetTickCount())>0)) return;
    if (!CHECK(CreateDirectoryW(root,NULL))) return;
    int child = 0, created = 0;
    if (!CHECK(swprintf(dir,MAX_PATH,L"%ls\\" FOLDER,root)>0)) goto done;
    if (!CHECK(swprintf(file,MAX_PATH,L"%ls\\" LEAF,dir)>0)) goto done;
    child = CHECK(CreateDirectoryW(dir,NULL));
    if (!child) goto done;
    HANDLE f = CreateFileW(file,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    created = CHECK(f!=INVALID_HANDLE_VALUE);
    if (!created) goto done;
    DWORD bytes = 0;
    CHECK(WriteFile(f,sample,sizeof(sample),&bytes,NULL) && bytes==sizeof(sample));
    CHECK(CloseHandle(f));
    if (!CHECK(SetCurrentDirectoryW(root))) goto done;
    current(root);
    full(FOLDER,dir,FOLDER);
    full(FOLDER L"\\" LEAF,file,LEAF);
    full(L".\\" FOLDER L"/./" LEAF,file,LEAF);
    read_back(FOLDER L"\\" LEAF);
    if (!CHECK(SetCurrentDirectoryW(L".\\" FOLDER))) goto done;
    current(dir);
    full(L".",dir,FOLDER);
    full(LEAF,file,LEAF);
    full(L"..\\" FOLDER L"\\" LEAF,file,LEAF);
    full(L"..\\" FOLDER L"\\.\\" LEAF,file,LEAF);
    full(file,file,LEAF);
    read_back(LEAF);
    read_back(L".\\" LEAF);
    read_back(L"../" FOLDER L"/" LEAF);
    read_back(file);
    SetLastError(0);
    CHECK(!SetCurrentDirectoryW(L"does not exist") && GetLastError()==ERROR_FILE_NOT_FOUND);
    current(dir);
    CHECK(SetCurrentDirectoryW(L".."));
    current(root);
done:
    CHECK(SetCurrentDirectoryW(saved));
    current(saved);
    if (created) CHECK(DeleteFileW(file));
    if (child) CHECK(RemoveDirectoryW(dir));
    CHECK(RemoveDirectoryW(root));
}

int main(void) {
    run();
    printf("gspath arch=%u checks=%u failed=%u\n",(unsigned)(sizeof(void*)*8),checks,failed);
    return failed ? 1 : 0;
}
