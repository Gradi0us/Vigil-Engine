#include <windows.h>
#include <stdio.h>
int main(void){
 char base[MAX_PATH],p[512]; DWORD n=GetCurrentDirectoryA(sizeof base,base);
 if(!n||n>=sizeof base)return 1;
 const char *paths[]={"Vigil Probe\\Sample.dat","vigil probe\\SAMPLE.DAT",".\\Vigil Probe\\..\\Vigil Probe\\Sample.dat","Vigil Probe\\missing.dat","Absent\\sample.dat","Vigil Probe\\Sample.dat\\x","Vigil Probe\\Sample.dat."};
 for(int i=0;i<7;i++)for(int j=0;j<2;j++){
 snprintf(p,sizeof p,"%s%s%s",j?base:"",j?"\\":"",paths[i]);
 HANDLE h=CreateFileA(p,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
 DWORD e=h==INVALID_HANDLE_VALUE?GetLastError():0,r=0;char c=0;
 if(!e){ReadFile(h,&c,1,&r,NULL);CloseHandle(h);}
 printf("CASE storage.%d.%d %lu-%lu-%d\n",i,j,e,r,c);
 }
 return 0;
}
