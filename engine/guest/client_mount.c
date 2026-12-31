// Independent Win32 permission test for a mounted library. Build with a
// private RCDATA resource, ID 101 from verify_otg_manifest.guest_index().
// The index contains only validated relative names and expected sizes.
// Open existing files read-only, read both boundaries, never log their names.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static DWORD check_entry(const WCHAR *name, uint64_t expected) {
    HANDLE f = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f==INVALID_HANDLE_VALUE) return GetLastError() ? GetLastError() : ERROR_OPEN_FAILED;
    DWORD error=0, got=0;
    LARGE_INTEGER size={0}, end;
    unsigned char byte;
    end.QuadPart=-1;
    if (!GetFileSizeEx(f,&size)) error=GetLastError() ? GetLastError() : ERROR_READ_FAULT;
    else if ((uint64_t)size.QuadPart!=expected) error=ERROR_BAD_LENGTH;
    else if (expected) {
        if (!ReadFile(f,&byte,1,&got,NULL) || got!=1) error=ERROR_READ_FAULT;
        else if (!SetFilePointerEx(f,end,NULL,FILE_END)) error=ERROR_SEEK;
        else if (!ReadFile(f,&byte,1,&got,NULL) || got!=1) error=ERROR_READ_FAULT;
    }
    if (!CloseHandle(f) && !error) error=ERROR_INVALID_HANDLE;
    return error;
}
int wmain(int argc, wchar_t **argv) {
    const WCHAR *root=argc>1 ? argv[1] : L"C:\\HoYoPlay\\games\\Genshin Impact game";
    if (!SetCurrentDirectoryW(root)) { printf("ERR volume %lu\n",GetLastError()); return 2; }
    HRSRC res=FindResourceW(NULL,MAKEINTRESOURCEW(101),MAKEINTRESOURCEW(10));
    HGLOBAL handle=res ? LoadResource(NULL,res) : NULL;
    const BYTE *p=handle ? LockResource(handle) : NULL;
    DWORD bytes=res ? SizeofResource(NULL,res) : 0;
    if (!p || bytes<8 || memcmp(p,"VGM1",4)) return 3;
    const BYTE *end=p+bytes;
    uint32_t count=0, failures=0;
    uint64_t total=0;
    memcpy(&count,p+4,4);
    p+=8;
    if (!count || count>1000000) return 4;
    for (uint32_t i=0;i<count;i++) {
        uint64_t size;
        uint16_t n;
        WCHAR path[2049];
        if (end-p<10) return 5;
        memcpy(&size,p,8);
        memcpy(&n,p+8,2);
        p+=10;
        if (!n || n>=2049 || end-p<2*n) return 5;
        memcpy(path,p,2*n);
        path[n]=0;
        p+=2*n;
        if (path[0]=='\\' || wcslen(path)!=n || wcspbrk(path,L":/") ||
            !wcsncmp(path,L"..\\",3) || wcsstr(path,L"\\..\\") ||
            (n>=3 && !wcscmp(path+n-3,L"\\..")) || !wcscmp(path,L"..")) return 6;
        DWORD e=check_entry(path,size);
        if (e) {
            if (++failures<=12) printf("ERR mount index=%u code=%lu\n",i,e);
        } else total+=size;
    }
    if (p!=end) return 7;
    printf("QA mount opened=%u total=%u errors=%u represented_bytes=%llu\n",
           count-failures,count,failures,(unsigned long long)total);
    return failures!=0;
}
