#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#define HYP L"Software\\Cognosphere\\HYP\\1_0"
#define HOME L"C:\\HoYoPlay"
#define GAME HOME L"\\games\\Genshin Impact game"
static int duplicates(void){
 HCERTSTORE roots=CertOpenSystemStoreW(0,L"ROOT");
 HCERTSTORE mem=CertOpenStore(CERT_STORE_PROV_MEMORY,0,0,0,NULL);
 PCCERT_CONTEXT first=roots?CertEnumCertificatesInStore(roots,NULL):NULL,cur=NULL;
 int count=0,added=0;
 if(first&&mem){
   for(int i=0;i<2;i++)added+=!!CertAddEncodedCertificateToStore(mem,X509_ASN_ENCODING,
        first->pbCertEncoded,first->cbCertEncoded,CERT_STORE_ADD_ALWAYS,NULL);
   while(count<5 && (cur=CertEnumCertificatesInStore(mem,cur)))count++;
 }
 if(cur)CertFreeCertificateContext(cur);
 if(first)CertFreeCertificateContext(first);
 if(mem)CertCloseStore(mem,0);
 if(roots)CertCloseStore(roots,0);
 printf("HYPQA memory_added=%d enumerated=%d\n",added,count);
 return added!=2||count!=2;
}
static int field(const wchar_t *key,const wchar_t *name,const wchar_t *value){
 HKEY k; DWORD ty=0,n=0; wchar_t buf[512]={0};
#ifdef REGISTER_LOCAL_HYP
 LONG r=RegCreateKeyExW(HKEY_CURRENT_USER,key,0,NULL,0,KEY_QUERY_VALUE|KEY_SET_VALUE,NULL,&k,NULL);
#else
 LONG r=RegOpenKeyExW(HKEY_CURRENT_USER,key,0,KEY_QUERY_VALUE,&k);
#endif
 if(r){printf("HYPQA %ls key_error=%ld\n",name,r);return 1;}
 n=sizeof(buf)-sizeof(wchar_t);
 r=RegQueryValueExW(k,name,NULL,&ty,(BYTE*)buf,&n);
 if(!r && ty==REG_SZ)for(wchar_t *s=buf;*s;s++)if(*s==L'/')*s=L'\\';
 printf("HYPQA %ls query=%ld match=%d\n",name,r,!r&&ty==REG_SZ&&!_wcsicmp(buf,value));
#ifdef REGISTER_LOCAL_HYP
 if(r==ERROR_FILE_NOT_FOUND){
   r=RegSetValueExW(k,name,0,REG_SZ,(const BYTE*)value,(DWORD)((wcslen(value)+1)*sizeof(wchar_t)));
   printf("HYPQA %ls write=%ld\n",name,r);
 }else if(!r && (ty!=REG_SZ || _wcsicmp(buf,value))) r=ERROR_ALREADY_EXISTS;
#endif
 RegCloseKey(k);
 return r!=0;
}
int main(void){
 HCERTSTORE st=CertOpenSystemStoreW(0,L"ROOT");
 PCCERT_CONTEXT p=NULL; int n=0;
 if(st){
   while(n<4096&&(p=CertEnumCertificatesInStore(st,p)))n++;
   if(p)CertFreeCertificateContext(p);
   CertCloseStore(st,0);
 }
 printf("HYPQA roots=%d\n",n);
#ifdef REGISTER_LOCAL_HYP
 if(GetFileAttributesW(HOME L"\\launcher.exe")==INVALID_FILE_ATTRIBUTES ||
    GetFileAttributesW(GAME L"\\GenshinImpact.exe")==INVALID_FILE_ATTRIBUTES ||
    GetFileAttributesW(GAME L"\\config.ini")==INVALID_FILE_ATTRIBUTES)return 10;
#endif
 int errors=field(HYP,L"InstallPath",HOME);
#ifdef REGISTER_LOCAL_HYP
 if(errors)return 11;
#endif
 errors+=field(HYP L"\\hk4e_global",L"GameInstallPath",GAME);
#ifdef REGISTER_LOCAL_HYP
 if(errors)return 12;
#endif
 errors+=field(HYP L"\\hk4e_global",L"GameBiz",L"hk4e_global");
 errors+=field(HYP L"\\hk4e_global",L"GamePackageName",L"");
 return errors+duplicates();
}
