// Public WinHTTP contract. Local handles by default. Compile with
// -DQA_HTTPS to also issue one HEAD without login, cookies or a response body.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <stdio.h>
#include <string.h>
static unsigned checks,errors;
#define CHECK(x) do{checks++; if(!(x)){errors++;printf("ERR httpctx line=%d winerr=%lu\n",__LINE__,GetLastError());}}while(0)
static void context(HINTERNET handle, const char *label) {
    DWORD_PTR expected=sizeof(void *)==8?(DWORD_PTR)0x1234567834567890ull:0x34567890;
    struct {DWORD_PTR value,canary;} got={0,0x78560123};
    DWORD size=sizeof(got.value);
    BOOL ok=WinHttpSetOption(handle,WINHTTP_OPTION_CONTEXT_VALUE,&expected,sizeof expected);
    DWORD err=ok?0:GetLastError();
    CHECK(ok);
    ok=WinHttpQueryOption(handle,WINHTTP_OPTION_CONTEXT_VALUE,&got,&size);
    printf("QA httpctx %s seterr=%lu ok=%d n=%lu same=%d\n",label,err,ok,size,got.value==expected);
    CHECK(ok && size==sizeof expected && got.value==expected && got.canary==0x78560123);
    size=sizeof(got.value)-1;
    CHECK(!WinHttpQueryOption(handle,WINHTTP_OPTION_CONTEXT_VALUE,&got,&size)
        && GetLastError()==ERROR_INSUFFICIENT_BUFFER && size==sizeof got.value);
    size=0;
    CHECK(!WinHttpQueryOption(handle,WINHTTP_OPTION_CONTEXT_VALUE,NULL,&size)
        && GetLastError()==ERROR_INSUFFICIENT_BUFFER && size==sizeof got.value);
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    HINTERNET s=WinHttpOpen(L"Vigil-WinHTTP-Test/1.0",WINHTTP_ACCESS_TYPE_NO_PROXY,NULL,NULL,0);
    if(!s)return 2;
    HINTERNET con=WinHttpConnect(s,L"genshin.hoyoverse.com",443,0);
    if(!con)return 3;
    HINTERNET req=WinHttpOpenRequest(con,L"HEAD",L"/",NULL,NULL,NULL,WINHTTP_FLAG_SECURE);
    if(!req)return 4;
    context(s,"session"); context(con,"connect"); context(req,"request");
#ifdef QA_HTTPS
    DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_REDIRECTS;
    CHECK(WinHttpSetOption(req,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable));
    CHECK(WinHttpSetTimeouts(req,4000,4000,4000,5000));
    BOOL ok=WinHttpSendRequest(req,NULL,0,NULL,0,0,0) && WinHttpReceiveResponse(req,NULL);
    CHECK(ok);
    if(ok) {
        DWORD code=0,n=sizeof code;
        CHECK(WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&code,&n,NULL));
        printf("QA httpctx HEAD status=%lu\n",code);
        struct {PCCERT_CONTEXT p; DWORD_PTR canary;} peer={NULL,0x56789012};
        n=0;
        CHECK(!WinHttpQueryOption(req,WINHTTP_OPTION_SERVER_CERT_CONTEXT,NULL,&n)
               && GetLastError()==ERROR_INSUFFICIENT_BUFFER && n==sizeof peer.p);
        n=sizeof peer.p;
        ok=WinHttpQueryOption(req,WINHTTP_OPTION_SERVER_CERT_CONTEXT,&peer,&n);
        CHECK(ok && peer.p && n==sizeof peer.p && peer.canary==0x56789012);
        if(ok && peer.p) {
            CHECK(peer.p->pCertInfo && peer.p->cbCertEncoded);
            CHECK(CertFreeCertificateContext(peer.p));
        }
    }
#endif
    WinHttpCloseHandle(req);WinHttpCloseHandle(con);WinHttpCloseHandle(s);
    printf("QA httpctx size=%u checks=%u errors=%u\n",(unsigned)sizeof(void*),checks,errors);
    return errors?1:0;
}
