#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <stdio.h>
static int scan(void){
 HCERTSTORE s=CertOpenSystemStoreW(0,L"ROOT");
 if(!s)return 1;
 DWORD count=0,start=GetTickCount();
 int ok=1;
 for(int i=0;i<10;i++){
  PCCERT_CONTEXT p=NULL;
  DWORD n=0;
  while((p=CertEnumCertificatesInStore(s,p))!=NULL){
   if(++n>16384){CertFreeCertificateContext(p);ok=0;break;}
  }
  if(!n||(i&&count!=n)||GetLastError()!=(DWORD)CRYPT_E_NOT_FOUND){ok=0;break;}
  count=n;
 }
 printf("ROOT count=%lu elapsed_ms=%lu\nQA643 stable=%d\n",count,GetTickCount()-start,ok);
 CertCloseStore(s,0);
 return !ok;
}
static DWORD policy(PCCERT_CHAIN_CONTEXT chain,LPWSTR host){
 SSL_EXTRA_CERT_CHAIN_POLICY_PARA x={sizeof(x)};
 x.dwAuthType=AUTHTYPE_SERVER;
 x.pwszServerName=host;
 CERT_CHAIN_POLICY_PARA p={sizeof(p)};
 p.pvExtraPolicyPara=&x;
 CERT_CHAIN_POLICY_STATUS st={sizeof(st)};
 return chain&&CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL,chain,&p,&st)?st.dwError:0xffffffff;
}
static int probe(DWORD protocol) {
 HINTERNET s=WinHttpOpen(L"VigilQA/1",WINHTTP_ACCESS_TYPE_NO_PROXY,NULL,NULL,0);
 if(!s)return 1;
 WinHttpSetTimeouts(s,3000,4000,5000,6000);
 BOOL set=WinHttpSetOption(s,WINHTTP_OPTION_SECURE_PROTOCOLS,&protocol,sizeof(protocol));
 HINTERNET c=set?WinHttpConnect(s,L"sg-downloader-api.hoyoverse.com",443,0):NULL;
 HINTERNET r=c?WinHttpOpenRequest(c,L"GET",L"/downloader/sophon/api/getParamsConfig",NULL,NULL,NULL,WINHTTP_FLAG_SECURE):NULL;
 DWORD status=0,n=sizeof(status);
 BOOL ok=r&&WinHttpSendRequest(r,NULL,0,NULL,0,0,0)&&WinHttpReceiveResponse(r,NULL)&&
 WinHttpQueryHeaders(r,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&n,NULL);
 DWORD err=ok?0:GetLastError();
 PCCERT_CONTEXT cert=NULL;n=sizeof(cert);
 BOOL peer=ok&&WinHttpQueryOption(r,WINHTTP_OPTION_SERVER_CERT_CONTEXT,&cert,&n)&&cert;
 CERT_CHAIN_PARA cp={sizeof(cp)};
 PCCERT_CHAIN_CONTEXT chain=NULL;
 BOOL valid=peer&&CertGetCertificateChain(NULL,cert,NULL,cert->hCertStore,&cp,CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL,NULL,&chain)&&chain&&!chain->TrustStatus.dwErrorStatus;
 printf("QA643 protocol=%lx set=%d status=%lu error=%lu peer=%d trusted=%d\n",protocol,!!set,status,err,!!peer,!!valid);
 DWORD good=policy(chain,L"sg-downloader-api.hoyoverse.com"),wrong=policy(chain,L"wrong.invalid");
 printf("QA643 protocol=%lx expected=%08lx mismatch=%08lx\n",protocol,good,wrong);
#ifdef VIGIL_FRAGMENT_READ
 unsigned long chunks=0, total=0;
 if(valid && !good && status==200){
    for(;;){
        char buf[37];
        DWORD got=0;
        if(!WinHttpReadData(r,buf,sizeof(buf),&got)){ok=FALSE;break;}
        if(!got)break;
        total+=got;
        if(++chunks>32768){ok=FALSE;break;}
    }
 }
 printf("QA654 protocol=%lx eof=%d multiple=%d bytes=%lu\n",protocol,!!ok,chunks>1,total);
 if(!ok||chunks<2)valid=FALSE;
#endif
 if(chain)CertFreeCertificateChain(chain);
 if(cert)CertFreeCertificateContext(cert);
 if(r)WinHttpCloseHandle(r);
 if(c)WinHttpCloseHandle(c);
 WinHttpCloseHandle(s);
 return good||wrong!=(DWORD)CERT_E_CN_NO_MATCH||!valid||status!=200;
}
int main(void){int e=scan(),a=probe(0x800),b=probe(0x2000);return e||a||b;}
