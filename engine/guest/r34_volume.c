/* MSVC x64 + x86, fresh writable working directory on local NTFS or Vigil.
 * Never accesses a raw disk or requires drivers, services or elevation. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int checks, errors;
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("FAIL line=%d %s\n",__LINE__,#x); } } while (0)

static BOOL query(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, void *out, DWORD size) {
    memset(out,0,size);
    SetLastError(0x3456);
    BOOL ok=GetFileInformationByHandleEx(h,cls,out,size);
    DWORD err=GetLastError();
    if (!ok) printf("FAIL class=%d size=%lu error=%lu\n",(int)cls,size,err);
    CHECK(ok);
    return ok;
}

static void bad_length(HANDLE h, FILE_INFO_BY_HANDLE_CLASS cls, DWORD size) {
    union { FILE_STORAGE_INFO storage; FILE_ID_INFO id; unsigned char raw[128]; } out;
    memset(out.raw,0x5a,sizeof(out.raw));
    SetLastError(0x3456);
    BOOL ok=GetFileInformationByHandleEx(h,cls,out.raw,size-1);
    DWORD err=GetLastError();
    printf("short class=%d ok=%d err=%lu\n",(int)cls,ok,err);
    CHECK(!ok && err==ERROR_BAD_LENGTH);
    CHECK(out.raw[size-1]==0x5a && out.raw[size]==0x5a);
}

static int power2(DWORD n) { return n && !(n&(n-1)); }

static void inspect(HANDLE f, HANDLE second, HANDLE other, DWORD sector) {
    FILE_STORAGE_INFO si;
    FILE_ALIGNMENT_INFO align;
    FILE_STANDARD_INFO std;
    FILE_ID_INFO id1,id2,id3;
    BY_HANDLE_FILE_INFORMATION basic={0};
    CHECK(GetFileInformationByHandle(f,&basic));
    if (query(f,FileStandardInfo,&std,sizeof std)) {
        CHECK(std.EndOfFile.QuadPart==8193);
        CHECK(std.AllocationSize.QuadPart>=std.EndOfFile.QuadPart);
        CHECK(std.NumberOfLinks==1 && !std.Directory && !std.DeletePending);
    }
    if (query(f,FileStorageInfo,&si,sizeof si)) {
        printf("storage logical=%lu physical=%lu performance=%lu effective=%lu\n",
            si.LogicalBytesPerSector,si.PhysicalBytesPerSectorForAtomicity,
            si.PhysicalBytesPerSectorForPerformance,si.FileSystemEffectivePhysicalBytesPerSectorForAtomicity);
        CHECK(si.LogicalBytesPerSector==sector && power2(si.LogicalBytesPerSector));
        CHECK(si.PhysicalBytesPerSectorForAtomicity>=sector && power2(si.PhysicalBytesPerSectorForAtomicity));
        CHECK(si.PhysicalBytesPerSectorForPerformance>=sector && power2(si.PhysicalBytesPerSectorForPerformance));
        CHECK(si.FileSystemEffectivePhysicalBytesPerSectorForAtomicity>=sector && power2(si.FileSystemEffectivePhysicalBytesPerSectorForAtomicity));
    }
    if (query(f,FileAlignmentInfo,&align,sizeof align)) {
        printf("alignment mask=%lu\n",align.AlignmentRequirement);
        CHECK(power2(align.AlignmentRequirement+1));
    }
    if (query(f,FileIdInfo,&id1,sizeof id1)) {
        ULONGLONG lo=0;
        memcpy(&lo,id1.FileId.Identifier,sizeof lo);
        CHECK((DWORD)id1.VolumeSerialNumber==basic.dwVolumeSerialNumber);
        CHECK(lo!=0 && (DWORD)lo==basic.nFileIndexLow && (DWORD)(lo>>32)==basic.nFileIndexHigh);
        if (query(second,FileIdInfo,&id2,sizeof id2))
            CHECK(!memcmp(&id1,&id2,sizeof id1));
        if (query(other,FileIdInfo,&id3,sizeof id3)) {
            CHECK(id1.VolumeSerialNumber==id3.VolumeSerialNumber);
            CHECK(memcmp(&id1.FileId,&id3.FileId,sizeof id1.FileId)!=0);
        }
    }
    bad_length(f,FileStorageInfo,sizeof si);
    bad_length(f,FileAlignmentInfo,sizeof align);
    bad_length(f,FileIdInfo,sizeof id1);
}

int main(void) {
    const WCHAR *a=L"r34-volume-a.bin", *b=L"r34-volume-b.bin";
    DWORD spc=0, sector=0, freeClusters=0, total=0;
    ULARGE_INTEGER bytes={0};
    CHECK(GetDiskFreeSpaceW(NULL,&spc,&sector,&freeClusters,&total));
    CHECK(power2(spc) && power2(sector) && total && freeClusters<=total);
    CHECK(GetDiskFreeSpaceExW(NULL,NULL,&bytes,NULL));
    CHECK(bytes.QuadPart && (ULONGLONG)total*spc*sector==bytes.QuadPart);
    static const unsigned char payload[8193]={1};
    HANDLE f=CreateFileW(a,GENERIC_READ|GENERIC_WRITE,7,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    CHECK(f!=INVALID_HANDLE_VALUE);
    if (f!=INVALID_HANDLE_VALUE) {
        DWORD written=0;
        CHECK(WriteFile(f,payload,sizeof payload,&written,NULL) && written==sizeof payload);
        HANDLE second=CreateFileW(a,GENERIC_READ,7,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
        HANDLE other=CreateFileW(b,GENERIC_READ|GENERIC_WRITE,7,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        CHECK(second!=INVALID_HANDLE_VALUE);
        CHECK(other!=INVALID_HANDLE_VALUE);
        if (second!=INVALID_HANDLE_VALUE && other!=INVALID_HANDLE_VALUE) inspect(f,second,other,sector);
        if (second!=INVALID_HANDLE_VALUE) CHECK(CloseHandle(second));
        if (other!=INVALID_HANDLE_VALUE) { CHECK(CloseHandle(other)); CHECK(DeleteFileW(b)); }
        CHECK(CloseHandle(f));
        CHECK(DeleteFileW(a));
    }
    printf("QA R34_VOLUME checks=%d errors=%d\n",checks,errors);
    return errors!=0;
}
