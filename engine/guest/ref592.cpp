#include <windows.h>
#include <cstdio>
#include <initializer_list>
#include <string>
int main(){
 HANDLE token;
 if(OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)){
  for(auto cls:{TokenElevation,TokenElevationType,TokenIntegrityLevel,TokenVirtualizationEnabled,TokenIsAppContainer}){
   DWORD n=0;BYTE buf[512]={};
   BOOL ok=GetTokenInformation(token,cls,buf,sizeof buf,&n);
   DWORD value=*(DWORD*)buf;
   if(ok&&cls==TokenIntegrityLevel){
    PSID sid=((TOKEN_MANDATORY_LABEL*)buf)->Label.Sid;
    value=*GetSidSubAuthority(sid,*GetSidSubAuthorityCount(sid)-1);
   }
   printf("QA592 token%d %lu %lu %lu\n",int(cls),ok?0:GetLastError(),n,value);
  }
  using NtQuery=LONG (NTAPI*)(HANDLE,int,void*,DWORD,DWORD*);
  auto query=(NtQuery)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationToken");
  if(!query)return 6;
  for(DWORD cap:{0UL,1UL,3UL,4UL,5UL,8UL,64UL}){
   DWORD n=99;DWORD v[16]={};
   BOOL ok=GetTokenInformation(token,TokenElevation,v,cap,&n);
   printf("QA592 elev%lu %lu %lu\n",cap,ok?0:GetLastError(),n);
   n=99;
   LONG status=query(token,TokenElevation,v,cap,&n);
   printf("QA592 nt%lu %08lx %lu\n",cap,status,n);
  }
  CloseHandle(token);
 }
 wchar_t tmp[MAX_PATH],f[MAX_PATH];if(!GetTempPathW(MAX_PATH,tmp)||!GetTempFileNameW(tmp,L"vqa",0,f))return 2;
 std::wstring file=f,dir=tmp;
 int id=0;
 for(auto path:{dir,dir+L".",dir+L"..",file,file+L"\\",file+L"\\abc",file+L".absent",file+L".absent\\a",file+L".absent\\..\\.",std::wstring(L"C:\\"),std::wstring(L"C:\\Windows\\System32\\config"),std::wstring(L"C:\\Windows\\System32\\wbem")}){
  for(DWORD flags:{0UL,DWORD(FILE_FLAG_BACKUP_SEMANTICS)}) {
   HANDLE h=CreateFileW(path.c_str(),0,7,NULL,OPEN_EXISTING,flags,NULL);
   DWORD err=h==INVALID_HANDLE_VALUE?GetLastError():0;
   printf("QA592 file%d.%d %lu\n",id,!!flags,err);
   if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);
  }
  DWORD a=GetFileAttributesW(path.c_str());printf("QA592 attr%d %lu\n",id,a==INVALID_FILE_ATTRIBUTES?GetLastError():0);id++;
 }
 return DeleteFileW(f)?0:3;
}

