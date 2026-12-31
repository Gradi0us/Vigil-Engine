#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
int main(void) {
 HCERTSTORE s=CertOpenSystemStoreW(0,L"ROOT");
 if(!s) return 1;
 PCCERT_CONTEXT x=NULL;
 int count=0,failed=0;
 while((x=CertEnumCertificatesInStore(s,x))!=NULL){
  BYTE b[32]; DWORD n=sizeof b;
  if(!CertGetCertificateContextProperty(x,107,b,&n)||n!=32)failed++;
  if(!count++){
   DWORD sizes[]={0,1,31,32,33};
   for(int i=0;i<5;i++){
    BYTE buf[33];DWORD len=sizes[i];SetLastError(555);
    BOOL ok=CertGetCertificateContextProperty(x,107,i?buf:NULL,&len);
    DWORD e=GetLastError();printf("QA598 cap=%lu ok=%d n=%lu err=%lu\n",sizes[i],ok,len,ok?0:e);
   }
  }
  if(count>5000)return 2;
 }
 DWORD e=GetLastError();
 printf("QA598 roots=%d failed=%d end=%08lx\n",count,failed,e);
 CertCloseStore(s,0);
 HANDLE h=CreateFileW(L"C:\\ssl\\openssl.cnf",GENERIC_READ,7,NULL,OPEN_EXISTING,0,NULL);
 e=GetLastError();printf("QA598 config=%lu\n",h==INVALID_HANDLE_VALUE?e:0);
 if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);
 return 0;
}
