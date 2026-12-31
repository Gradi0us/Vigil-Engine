#include <windows.h>
#include <msiquery.h>
#include <stdio.h>
int main(void){
 HMODULE m=LoadLibraryW(L"msi.dll");
 if(!m)return 1;
 unsigned ord[]={8,17,118,125};
 const char *name[]={"MsiCloseHandle","MsiCreateRecord","MsiRecordGetStringW","MsiRecordSetStringW"};
 for(int i=0;i<4;i++){
    FARPROC p=GetProcAddress(m,MAKEINTRESOURCEA(ord[i]));
    if(!p||p!=GetProcAddress(m,name[i]))return 2+i;
 }
 MSIHANDLE rec=MsiCreateRecord(1);
 WCHAR s[16]={0};DWORD n=16;
 if(!rec||MsiRecordSetStringW(rec,0,L"Vigil")||MsiRecordGetStringW(rec,0,s,&n)||wcscmp(s,L"Vigil"))return 6;
 if(MsiCloseHandle(rec))return 7;
 puts("WOWQA MSI ordinals and record passed");
 return 0;
}
