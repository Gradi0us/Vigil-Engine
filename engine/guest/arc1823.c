#include <windows.h>
#include <stdio.h>
int main(void) {
 SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
 STARTUPINFOW si={sizeof(si)}; PROCESS_INFORMATION pi={0};
 si.dwFlags=STARTF_USESTDHANDLES;
 si.hStdInput=CreateFileW(L"NUL",GENERIC_READ,7,&sa,OPEN_EXISTING,0,NULL);
 si.hStdOutput=CreateFileW(L"C:\\ArchiveQA\\out.txt",GENERIC_WRITE,7,&sa,CREATE_ALWAYS,0,NULL);
 si.hStdError=CreateFileW(L"C:\\ArchiveQA\\err.txt",GENERIC_WRITE,7,&sa,CREATE_ALWAYS,0,NULL);
 WCHAR line[]=L"7z.exe i";
 if(!CreateProcessW(L"C:\\ArchiveQA\\7z.exe",line,NULL,NULL,TRUE,0,NULL,L"C:\\ArchiveQA",&si,&pi))return 3;
 if(WaitForSingleObject(pi.hProcess,10000)!=WAIT_OBJECT_0)return 4;
 DWORD code=259;SetLastError(0x1234);
 BOOL ok=GetExitCodeProcess(pi.hProcess,&code);
 DWORD last=GetLastError(),out=GetFileSize(si.hStdOutput,NULL),err=GetFileSize(si.hStdError,NULL);
 printf("ARCQA code=%lu last=%lu out=%lu err=%lu\n",code,last,out,err);
 CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
 CloseHandle(si.hStdInput);CloseHandle(si.hStdOutput);CloseHandle(si.hStdError);
 return !ok||code||!out||err;
}
