/* Read-only Win32 identity checks across path, directory, handle and cwd.
 * Build using MSVC x86 / x64 with /MD /O2 /W4 /WX.
 * Default checks the running fixture and guest temp. Optional argv[1] is
 * a regular fixture file on a second drive. Never logs names or serials. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

#define CAP 2048
static int checks, errors;
static const char *phase;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++errors; \
    printf("FAIL phase=%s line=%d expr=%s\n", phase, __LINE__, #expr); } } while (0)
typedef struct {
    DWORD serial, component, flags;
    WCHAR label[128], fs[64];
} Volume;

static void compare(const Volume *a, const Volume *b) {
    CHECK(a->serial == b->serial);
    CHECK(a->component == b->component);
    CHECK(a->flags == b->flags);
    CHECK(!wcscmp(a->label, b->label));
    CHECK(!wcscmp(a->fs, b->fs));
}

static void probe(const WCHAR *name, int directory) {
    WCHAR full[CAP]={0}, root[CAP]={0}, dir[CAP]={0}, saved[CAP]={0}, *leaf=NULL;
    DWORD n=GetFullPathNameW(name,CAP,full,&leaf);
    CHECK(n && n<CAP);
    if (!n || n>=CAP) return;
    wcscpy_s(dir,CAP,full);
    if (!directory) {
        CHECK(leaf && leaf>full && leaf<=full+n);
        if (!leaf || leaf<=full || leaf>full+n) return;
        dir[leaf-full]=0;
    }
    BOOL ok=GetVolumePathNameW(full,root,CAP);
    CHECK(ok && root[0]);
    if (!ok || !root[0]) return;
    CHECK(root[wcslen(root)-1]==L'\\');
    CHECK(!_wcsnicmp(root,full,wcslen(root)));
    Volume path={0}, byHandle={0}, current={0};
    ok=GetVolumeInformationW(root,path.label,128,&path.serial,&path.component,&path.flags,path.fs,64);
    CHECK(ok);
    if (!ok) return;
    CHECK(path.component && path.fs[0]);
    ULARGE_INTEGER avail={0}, total={0}, freeSpace={0}, rootTotal={0}, cwdTotal={0};
    CHECK(GetDiskFreeSpaceExW(dir,&avail,&total,&freeSpace));
    CHECK(total.QuadPart && avail.QuadPart<=freeSpace.QuadPart && avail.QuadPart<=total.QuadPart);
    CHECK(GetDiskFreeSpaceExW(root,NULL,&rootTotal,NULL));
    CHECK(rootTotal.QuadPart==total.QuadPart);
    printf("QA disk phase=%s drive=%c totalMiB=%llu rootMiB=%llu availableMiB=%llu\n",
           phase,(int)root[0],total.QuadPart>>20,rootTotal.QuadPart>>20,avail.QuadPart>>20);
    n=GetCurrentDirectoryW(CAP,saved);
    CHECK(n && n<CAP);
    if (n && n<CAP) {
        ok=SetCurrentDirectoryW(dir);
        CHECK(ok);
        if (ok) {
            CHECK(GetDiskFreeSpaceExW(NULL,NULL,&cwdTotal,NULL));
            CHECK(cwdTotal.QuadPart==total.QuadPart);
            ok=GetVolumeInformationW(NULL,current.label,128,&current.serial,&current.component,&current.flags,current.fs,64);
            CHECK(ok);
            if (ok) compare(&path,&current);
            CHECK(SetCurrentDirectoryW(saved));
        }
    }
    WIN32_FILE_ATTRIBUTE_DATA attr={0};
    CHECK(GetFileAttributesExW(full,GetFileExInfoStandard,&attr));
    CHECK(!!(attr.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==directory);
    HANDLE f=CreateFileW(full,GENERIC_READ,7,NULL,OPEN_EXISTING,
                         directory ? FILE_FLAG_BACKUP_SEMANTICS : 0,NULL);
    CHECK(f!=INVALID_HANDLE_VALUE);
    if (f==INVALID_HANDLE_VALUE) return;
    BY_HANDLE_FILE_INFORMATION fi={0};
    CHECK(GetFileInformationByHandle(f,&fi));
    CHECK(fi.dwVolumeSerialNumber==path.serial);
    CHECK(fi.dwFileAttributes==attr.dwFileAttributes);
    if (!directory) {
        LARGE_INTEGER size={0};
        CHECK(fi.nFileSizeHigh==attr.nFileSizeHigh && fi.nFileSizeLow==attr.nFileSizeLow);
        CHECK(GetFileSizeEx(f,&size));
        CHECK((DWORD)size.HighPart==attr.nFileSizeHigh && size.LowPart==attr.nFileSizeLow);
    }
    ok=GetVolumeInformationByHandleW(f,byHandle.label,128,&byHandle.serial,&byHandle.component,&byHandle.flags,byHandle.fs,64);
    CHECK(ok);
    if (ok) compare(&path,&byHandle);
    CHECK(CloseHandle(f));
}

int wmain(int argc, WCHAR **argv) {
    WCHAR path[CAP]={0};
    phase="exe";
    DWORD n=GetModuleFileNameW(NULL,path,CAP);
    CHECK(n && n<CAP);
    if (n && n<CAP) probe(path,0);
    phase="temp";
    n=GetTempPathW(CAP,path);
    CHECK(n && n<CAP);
    if (n && n<CAP) probe(path,1);
    if (argc==2) { phase="secondary"; probe(argv[1],0); }
    printf("QA GSVOLUME checks=%d errors=%d\n",checks,errors);
    return errors!=0;
}

