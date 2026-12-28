// Read/write only our own CREATE_NEW files. Large offsets are seek/read only.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static void emit(const char *op, unsigned i, DWORD value) {
    printf("CASE fs185.%s_%u %lu\n",op,i,value);
}

static DWORD err(BOOL ok) { return ok ? 0 : GetLastError(); }

static HANDLE create(const WCHAR *path) {
    return CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,NULL,
                       CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
}

static int paths(const WCHAR *dir) {
    static const WCHAR *names[]={
        L"two words.bin", L"Vi\u1ec7t Nam.dat", L"\u6e38\u620f.cfg",
        L"x\u0301 y.txt", L"asset-\xd83d\xde80.raw"
    };
    WCHAR file[MAX_PATH],alias[MAX_PATH],dest[MAX_PATH],buf[MAX_PATH];
    for (unsigned i=0;i<_countof(names);i++) {
        swprintf_s(file,_countof(file),L"%ls\\%ls",dir,names[i]);
        swprintf_s(alias,_countof(alias),L"%ls\\.\\%ls",dir,names[i]);
        swprintf_s(dest,_countof(dest),L"%ls\\moved-%ls",dir,names[i]);
        HANDLE h=create(file);
        emit("create",i,err(h!=INVALID_HANDLE_VALUE));
        if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
        WCHAR *leaf=NULL;
        DWORD n=GetFullPathNameW(alias,MAX_PATH,buf,&leaf);
        emit("normalize",i,n && n<MAX_PATH && leaf && !wcscmp(leaf,names[i]) &&
             !wcscmp(buf,file));
        emit("alias",i,GetFileAttributesW(alias)!=INVALID_FILE_ATTRIBUTES);
        WIN32_FIND_DATAW data;
        HANDLE found=FindFirstFileW(file,&data);
        emit("find",i,found!=INVALID_HANDLE_VALUE && !wcscmp(data.cFileName,names[i]));
        if (found!=INVALID_HANDLE_VALUE) FindClose(found);
        BOOL moved=h!=INVALID_HANDLE_VALUE && MoveFileW(file,dest);
        emit("move",i,moved && GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES &&
             GetFileAttributesW(dest)!=INVALID_FILE_ATTRIBUTES);
        BOOL deleted=h!=INVALID_HANDLE_VALUE && DeleteFileW(moved?dest:file);
        emit("delete",i,deleted);
        if (h!=INVALID_HANDLE_VALUE && !deleted) return 3;
    }
    return 0;
}

static void offsets(HANDLE h) {
    static const LONGLONG points[]={0x7fffffffLL,0xffffffffLL,0x100000000LL,
                                    0x100000003LL,0x200010000LL};
    for (unsigned i=0;i<_countof(points);i++) {
        LARGE_INTEGER p,q;
        p.QuadPart=points[i];
        emit("seek64",i,SetFilePointerEx(h,p,&q,FILE_BEGIN) && q.QuadPart==points[i]);
        BYTE b=0xa5;
        DWORD got=99;
        emit("past_eof",i,ReadFile(h,&b,1,&got,NULL) && !got && b==0xa5);
        p.QuadPart=0;
        emit("cursor64",i,SetFilePointerEx(h,p,&q,FILE_CURRENT) && q.QuadPart==points[i]);
        LONG high=0;
        SetLastError(0);
        DWORD low=SetFilePointer(h,0,&high,FILE_CURRENT);
        emit("split64",i,(low!=INVALID_SET_FILE_POINTER || !GetLastError()) &&
             low==(DWORD)points[i] && high==(LONG)(points[i]>>32));
        p.QuadPart=-points[i];
        emit("back64",i,SetFilePointerEx(h,p,&q,FILE_CURRENT) && !q.QuadPart);
        emit("size_unchanged",i,GetFileSizeEx(h,&q) && !q.QuadPart);
    }
}

static void mappings(HANDLE h) {
    static const DWORD sizes[]={1,4097,65536,65537};
    for (unsigned i=0;i<_countof(sizes);i++) {
        DWORD size=sizes[i],got=0;
        LARGE_INTEGER p;
        p.QuadPart=0;
        // Never extend the file at a stale position from the large-offset test.
        BOOL reset=SetFilePointerEx(h,p,NULL,FILE_BEGIN) && SetEndOfFile(h);
        emit("empty_reset",i,reset);
        HANDLE empty=CreateFileMappingW(h,NULL,PAGE_READWRITE,0,0,NULL);
        emit("empty_map",i,err(empty!=NULL));
        if (empty) CloseHandle(empty);
        HANDLE m=reset ? CreateFileMappingW(h,NULL,PAGE_READWRITE,0,size,NULL) : NULL;
        emit("section",i,m!=NULL);
        emit("expanded",i,GetFileSizeEx(h,&p) && p.QuadPart==size);
        BYTE *a=m ? MapViewOfFile(m,FILE_MAP_WRITE,0,0,size) : NULL;
        BYTE *b=m ? MapViewOfFile(m,FILE_MAP_READ,0,0,0) : NULL;
        emit("write_view",i,a!=NULL);
        emit("read_view",i,b!=NULL);
        if (a) a[size-1]=(BYTE)(0x41+i);
        emit("shared",i,b && b[size-1]==0x41+i);
        emit("flush",i,a && FlushViewOfFile(a,size));
        if (m) CloseHandle(m);
        emit("view_lifetime",i,b && b[size-1]==0x41+i);
        if (a) UnmapViewOfFile(a);
        if (b) UnmapViewOfFile(b);
        p.QuadPart=size-1;
        BYTE value=0;
        emit("persisted",i,SetFilePointerEx(h,p,NULL,FILE_BEGIN) &&
             ReadFile(h,&value,1,&got,NULL) && got==1 && value==0x41+i);
    }
}

int main(int argc, char **argv) {
    // Optional parent directory for a removable-volume run. Own only our fresh subdirectory.
    if (argc > 2) return 64;
    if (argc == 2 && !SetEnvironmentVariableA("TMP",argv[1])) return 65;
    char value[32];
    const char *key="VigilRef185Optional_B0AF";
    SetEnvironmentVariableA(key,NULL);
    SetLastError(0);
    DWORD found=GetEnvironmentVariableA(key,value,sizeof(value));
    emit("missing",0,found?0:GetLastError());
    if (!SetEnvironmentVariableA(key,"abcd")) return 66;
    emit("required",0,GetEnvironmentVariableA(key,NULL,0));
    emit("short",0,GetEnvironmentVariableA(key,value,3));
    emit("read",0,GetEnvironmentVariableA("vigilref185optional_b0af",value,5)==4 && !strcmp(value,"abcd"));
    if (!SetEnvironmentVariableA(key,NULL)) return 67;
    WCHAR temp[MAX_PATH],dir[MAX_PATH],file[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,temp);
    if (!n || n>=MAX_PATH-80) return 2;
    swprintf_s(dir,_countof(dir),L"%lsVigil185-%lu-%lu",temp,GetCurrentProcessId(),GetTickCount());
    if (!CreateDirectoryW(dir,NULL)) return 2;
    WCHAR canon[MAX_PATH],mixed[MAX_PATH];
    wcscpy_s(mixed,MAX_PATH,dir);
    for (WCHAR *q=mixed;*q;q++) if (*q==L'\\') *q=L'/';
    if(!SetEnvironmentVariableW(L"TMP",mixed)) return 68;
    DWORD got=GetTempPathW(MAX_PATH,canon);
    emit("tmpsep",0,got && got<MAX_PATH && wcschr(canon,L'/')==NULL && canon[got-1]==L'\\');
    int rc=paths(dir);
    swprintf_s(file,_countof(file),L"%ls\\probe.bin",dir);
    HANDLE h=create(file);
    if (h!=INVALID_HANDLE_VALUE) {
        offsets(h);
        CloseHandle(h);
        h=CreateFileW(file,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
        if (h!=INVALID_HANDLE_VALUE) { mappings(h); CloseHandle(h); }
        else rc=4;
        if (!DeleteFileW(file)) rc=5;
    } else rc=4;
    if (!RemoveDirectoryW(dir)) rc=6;
    return rc;
}
