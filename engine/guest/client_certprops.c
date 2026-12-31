// Win32 ABI test on an isolated certificate context. Only transient friendly
// names and application-private properties change. No persistent store access.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { checks++; if(!(x)) { errors++; printf("ERR props line=%d error=%08lx\n",__LINE__,GetLastError()); } } while(0)
static int checks, errors;
static void property(PCCERT_CONTEXT ctx,PCCERT_CONTEXT second,DWORD id) {
    WCHAR label[]=L"Vigil test";
    BYTE buf[96];
    DWORD needed=0;
    CRYPT_DATA_BLOB blob={sizeof label,(BYTE *)label};
    CHECK(CertSetCertificateContextProperty(ctx,id,0,&blob));
    label[0]=L'X';
    CHECK(CertGetCertificateContextProperty(second,id,NULL,&needed) && needed==sizeof label);
    if (id==CERT_FRIENDLY_NAME_PROP_ID) {
        WCHAR out[40]={0};
        char ansi[40]={0};
        CHECK(CertGetNameStringW(second,CERT_NAME_FRIENDLY_DISPLAY_TYPE,0,NULL,out,40)==11 &&
              !wcscmp(out,L"Vigil test"));
        CHECK(CertGetNameStringA(second,CERT_NAME_FRIENDLY_DISPLAY_TYPE,0,NULL,ansi,40)==11 &&
              !strcmp(ansi,"Vigil test"));
        CHECK(CertGetNameStringW(ctx,CERT_NAME_FRIENDLY_DISPLAY_TYPE,0,NULL,out,0)==11 &&
              !wcscmp(out,L"Vigil test"));
    }
    DWORD n=needed?needed-1:0;
    memset(buf,0xef,sizeof buf);
    CHECK(!CertGetCertificateContextProperty(ctx,id,buf,&n) && GetLastError()==ERROR_MORE_DATA && n==needed);
    n=sizeof buf;
    CHECK(CertGetCertificateContextProperty(ctx,id,buf,&n) && n==sizeof label &&
          !memcmp(buf,L"Vigil test",sizeof label) && buf[sizeof label]==0xef);
    int present=0,total=0;
    for(DWORD k=0;total<128 && (k=CertEnumCertificateContextProperties(ctx,k));total++)if(k==id)present++;
    CHECK(present==1 && total<128);
    CHECK(CertSetCertificateContextProperty(second,id,0,&blob));
    n=sizeof buf;
    CHECK(CertGetCertificateContextProperty(ctx,id,buf,&n) && n==sizeof label && !memcmp(buf,label,n));
    CHECK(CertSetCertificateContextProperty(second,id,0,NULL));
    n=sizeof buf;
    CHECK(!CertGetCertificateContextProperty(ctx,id,buf,&n) && GetLastError()==(DWORD)CRYPT_E_NOT_FOUND);
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    HCERTSTORE store=NULL;
    HCRYPTMSG msg=NULL;
    CHECK(CryptQueryObject(CERT_QUERY_OBJECT_FILE,L"sample.bin",CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
        CERT_QUERY_FORMAT_FLAG_BINARY,0,NULL,NULL,NULL,&store,&msg,NULL));
    if(!store||!msg)return 2;
    PCCERT_CONTEXT src=CertEnumCertificatesInStore(store,NULL);
    CHECK(src);
    if(!src)return 3;
    PCCERT_CONTEXT ctx=CertCreateCertificateContext(X509_ASN_ENCODING,src->pbCertEncoded,src->cbCertEncoded);
    CHECK(ctx);
    CertFreeCertificateContext(src); CryptMsgClose(msg); CertCloseStore(store,0);
    if(!ctx)return 4;
    PCCERT_CONTEXT second=CertDuplicateCertificateContext(ctx);
    CHECK(second);
    if(!second)return 5;
    property(ctx,second,CERT_FRIENDLY_NAME_PROP_ID);
    property(ctx,second,CERT_FIRST_USER_PROP_ID+9);
    CHECK(CertFreeCertificateContext(second));
    CHECK(CertFreeCertificateContext(ctx));
    printf("QA props checks=%d errors=%d\n",checks,errors);
    return errors?1:0;
}
