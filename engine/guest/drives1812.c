#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    char a[128];
    WCHAR w[128];
    DWORD mask = GetLogicalDrives(), required = 1;
    for (; mask; mask >>= 1) required += 4 * (mask & 1);
    if (required < 5 || required >= 128) return 1;
    printf("CASE drives.a.size %d\n", GetLogicalDriveStringsA(0,NULL)==required);
    printf("CASE drives.w.size %d\n", GetLogicalDriveStringsW(0,NULL)==required);
    printf("CASE drives.a.short %d\n", GetLogicalDriveStringsA(required-1,a)==required);
    printf("CASE drives.w.short %d\n", GetLogicalDriveStringsW(required-1,w)==required);
    memset(a,0x55,sizeof a);
    memset(w,0x55,sizeof w);
    printf("CASE drives.a.end %d\n", GetLogicalDriveStringsA(required,a)==required-1 &&
        !a[required-2] && !a[required-1] && a[required]==0x55);
    printf("CASE drives.w.end %d\n", GetLogicalDriveStringsW(required,w)==required-1 &&
        !w[required-2] && !w[required-1] && w[required]==0x5555);
    return 0;
}
