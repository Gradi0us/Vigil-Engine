#include <windows.h>
#include <stdio.h>
int main(void) {
 WCHAR path[MAX_PATH];
 UINT n=GetSystemDirectoryW(path,MAX_PATH);
 if(!n||n>=MAX_PATH-14) return 1;
 wcscat(path,L"\\cabinet.dll");
 const char *api[]={"FDICreate","FDICopy","FDIDestroy","FDIIsCabinet"};
 int errors=0;
 for (int i=0;i<2;i++) {
 HMODULE h=LoadLibraryW(i?path:L"cabinet.dll");
 if(!h){printf("WOWQA cabinet absolute=%d error=%lu\n",i,GetLastError());errors++;continue;}
 for(int k=0;k<4;k++) if(!GetProcAddress(h,api[k])){printf("WOWQA missing %s\n",api[k]);errors++;}
 const int ord[]={20,22,23,21};
 for(int k=0;k<4;k++) if(GetProcAddress(h,api[k])!=GetProcAddress(h,MAKEINTRESOURCEA(ord[k]))){printf("WOWQA ordinal mismatch %s\n",api[k]);errors++;}
 FreeLibrary(h);
 }
 printf("WOWQA cabinet errors=%d\n",errors);
 return errors;
}
