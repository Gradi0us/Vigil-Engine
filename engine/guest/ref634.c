#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <stdio.h>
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
 printf("QA634 protocol=%lx set=%d status=%lu error=%lu peer=%d trusted=%d\n",protocol,!!set,status,err,!!peer,!!valid);
 if(chain)CertFreeCertificateChain(chain);
 if(cert)CertFreeCertificateContext(cert);
 if(r)WinHttpCloseHandle(r);
 if(c)WinHttpCloseHandle(c);
 WinHttpCloseHandle(s);
 return !valid||status!=200;
}
int main(void){int a=probe(0x800),b=probe(0x2000);return a||b;}
