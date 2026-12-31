// Compare public, read-only certificate metadata on Windows and Vigil.
// Pass a benign Authenticode-signed application as sample.bin. No execution,
// key access, trust prompts, store writes or queries to external services.
// x86_64-w64-mingw32-gcc -O2 -static client_signed_meta.c -lcrypt32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks, failed;
#define CHECK(v) do { ++checks; if (!(v)) { ++failed; printf("ERR line=%d winerr=%08lx\n",__LINE__,GetLastError()); } } while (0)
static void *read_param(HCRYPTMSG msg,DWORD param,DWORD index,DWORD *bytes) {
    *bytes=0;
    BOOL ok=CryptMsgGetParam(msg,param,index,NULL,bytes);
    if (!ok || !*bytes || *bytes>(8u<<20)) {
        printf("QA meta unavailable id=%lu status=%08lx bytes=%lu\n",param,GetLastError(),*bytes);
        CHECK(0); return NULL;
    }
    DWORD n=*bytes;
    BYTE *buf=calloc(n+32,1);
    if (!buf) { CHECK(0);return NULL; }
    memset(buf+n,0x79,32);
    if (n>1) {
        DWORD small=1;
        SetLastError(0);
        BOOL reject=CryptMsgGetParam(msg,param,index,buf,&small);
        DWORD err=GetLastError();
        CHECK(!reject && err==ERROR_MORE_DATA && small==n);
    }
    CHECK(CryptMsgGetParam(msg,param,index,buf,bytes));
    CHECK(*bytes==n && buf[n]==0x79 && buf[n+31]==0x79);
    printf("QA meta id=%lu bytes=%lu\n",param,n);
    return buf;
}

// Compare text (including ordering and escaping), not just character counts.
// Test-only checksum of public display strings. Never a trust decision.
static uint32_t display_sum(const WCHAR *s,DWORD n) {
    uint32_t h=2166136261u;
    for(DWORD i=0;i<n;i++) h=(h^(uint16_t)s[i])*16777619u;
    return h;
}
static void names(PCCERT_CONTEXT c,DWORD flags) {
    const DWORD modes[]={CERT_NAME_SIMPLE_DISPLAY_TYPE,CERT_NAME_ATTR_TYPE,CERT_NAME_DNS_TYPE,
                         CERT_NAME_FRIENDLY_DISPLAY_TYPE,CERT_NAME_RDN_TYPE};
    DWORD fmt=CERT_X500_NAME_STR;
    for (unsigned i=0;i<sizeof(modes)/sizeof(modes[0]);i++) {
        void *arg=modes[i]==CERT_NAME_RDN_TYPE?(void*)&fmt:
                  modes[i]==CERT_NAME_ATTR_TYPE?(void*)szOID_COMMON_NAME:NULL;
        WCHAR out[2049]={0},short_name[4]={1,1,1,0x1234};
        DWORD n=CertGetNameStringW(c,modes[i],flags,arg,NULL,0);
        DWORD have=CertGetNameStringW(c,modes[i],flags,arg,out,2048);
        DWORD small=CertGetNameStringW(c,modes[i],flags,arg,short_name,3);
        CHECK(n>0 && n==have && n<2048 && wcslen(out)+1==n);
        CHECK(small>0 && small<=3 && !short_name[small-1] && short_name[3]==0x1234);
        WCHAR canary=0x1234;
        DWORD zero=CertGetNameStringW(c,modes[i],flags,arg,&canary,0);
        CHECK(zero==n && canary==0x1234);
        printf("QA name issuer=%lu id=%lu chars=%lu tiny=%lu query=%lu sum=%08x\n",
               flags,modes[i],n,small,zero,display_sum(out,have<=2048?have:0));
    }
    const DWORD fmts[]={CERT_X500_NAME_STR|CERT_NAME_STR_REVERSE_FLAG,
                       CERT_X500_NAME_STR|CERT_NAME_STR_SEMICOLON_FLAG,
                       CERT_X500_NAME_STR|CERT_NAME_STR_CRLF_FLAG,
                       CERT_X500_NAME_STR|CERT_NAME_STR_NO_QUOTING_FLAG};
    for(unsigned i=0;i<sizeof(fmts)/sizeof(fmts[0]);i++) {
        WCHAR out[2049]={0}, copy[2049]={0};
        CERT_NAME_BLOB *rdn=flags?&c->pCertInfo->Issuer:&c->pCertInfo->Subject;
        DWORD format=fmts[i];
        DWORD a=CertGetNameStringW(c,CERT_NAME_RDN_TYPE,flags,&format,out,2048);
        DWORD b=CertNameToStrW(X509_ASN_ENCODING,rdn,format,copy,2048);
        CHECK(a>1 && a==b && a<2048 && !memcmp(out,copy,a*sizeof(WCHAR)));
        printf("QA rdn issuer=%lu mode=%u length=%lu sum=%08x\n",
               flags,i,a,display_sum(out,a<=2048?a:0));
    }
}

static void usage(PCCERT_CONTEXT c,DWORD flags) {
    DWORD n=0;
    SetLastError(0);
    BOOL ok=CertGetEnhancedKeyUsage(c,flags,NULL,&n);
    DWORD e=GetLastError();
    if (!ok || !n || n>65536) {
        printf("QA usage mask=%lu ok=%d status=%08lx size=%lu\n",flags,ok,e,n);
        return;
    }
    BYTE *buf=calloc(n+16,1);
    if (!buf) { CHECK(0);return; }
    DWORD z=1;
    memset(buf+n,0x6a,16);
    CHECK(!CertGetEnhancedKeyUsage(c,flags,(PCERT_ENHKEY_USAGE)buf,&z) &&
           GetLastError()==ERROR_MORE_DATA && z==n);
    PCERT_ENHKEY_USAGE u=(PCERT_ENHKEY_USAGE)buf;
    z=n; SetLastError(0);
    ok=CertGetEnhancedKeyUsage(c,flags,u,&z);
    e=GetLastError();
    CHECK(ok && z==n && buf[n]==0x6a);
    if (ok) {
        CHECK(u->cUsageIdentifier<256);
        for (DWORD i=0;i<u->cUsageIdentifier && i<256;i++)
            CHECK(u->rgpszUsageIdentifier && u->rgpszUsageIdentifier[i] && *u->rgpszUsageIdentifier[i]);
    }
    printf("QA usage mask=%lu ok=%d status=%08lx size=%lu count=%lu\n",
        flags,ok,e,n,u->cUsageIdentifier);
    free(buf);
}

static int same(BYTE *a,DWORD an,BYTE *b,DWORD bn) {
    return an==bn && (!an || (a && b && !memcmp(a,b,an)));
}
static void check_attrs(const CRYPT_ATTRIBUTES *a,const CRYPT_ATTRIBUTES *b) {
    CHECK(a->cAttr==b->cAttr);
    if (a->cAttr!=b->cAttr || a->cAttr>1024) return;
    for (DWORD i=0;i<a->cAttr;i++) {
        CRYPT_ATTRIBUTE *p=&a->rgAttr[i],*q=&b->rgAttr[i];
        CHECK(!strcmp(p->pszObjId,q->pszObjId));
        CHECK(p->cValue==q->cValue);
        if (p->cValue!=q->cValue || p->cValue>1024) return;
        for (DWORD j=0;j<p->cValue;j++)
            CHECK(same(p->rgValue[j].pbData,p->rgValue[j].cbData,q->rgValue[j].pbData,q->rgValue[j].cbData));
    }
}

#ifdef QA_INPUT
// Run the same probe on an existing read-only input without copying it to
// a new drive. Never execute the input, dump identities or change trust.
int wmain(int argc,wchar_t **argv) {
    const wchar_t *file=argc>1?argv[1]:QA_INPUT;
#else
int main(void) {
    const wchar_t *file=L"sample.bin";
#endif
    setvbuf(stdout,NULL,_IONBF,0);
    DWORD encoding=0,type=0,format=0,sz=0,signers=0;
    HCERTSTORE store=NULL;
    HCRYPTMSG msg=NULL;
    CHECK(CryptQueryObject(CERT_QUERY_OBJECT_FILE,file,
          CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,CERT_QUERY_FORMAT_FLAG_BINARY,
          0,&encoding,&type,&format,&store,&msg,NULL));
    if (!store || !msg) return 2;
    CHECK(type==CERT_QUERY_CONTENT_PKCS7_SIGNED_EMBED && format==CERT_QUERY_FORMAT_BINARY);
    sz=sizeof signers;
    CHECK(CryptMsgGetParam(msg,CMSG_SIGNER_COUNT_PARAM,0,&signers,&sz) && signers);
    printf("QA sizes info=%u signer=%u alg=%u attrs=%u attr=%u\n",
           (unsigned)sizeof(CERT_INFO),(unsigned)sizeof(CMSG_SIGNER_INFO),
           (unsigned)sizeof(CRYPT_ALGORITHM_IDENTIFIER),(unsigned)sizeof(CRYPT_ATTRIBUTES),
           (unsigned)sizeof(CRYPT_ATTRIBUTE));
    CMSG_SIGNER_INFO *signer=read_param(msg,CMSG_SIGNER_INFO_PARAM,0,&sz);
    if (signer)
        printf("QA alg params=%lu,%lu oid_lengths=%u,%u\n",signer->HashAlgorithm.Parameters.cbData,
               signer->HashEncryptionAlgorithm.Parameters.cbData,
               (unsigned)strlen(signer->HashAlgorithm.pszObjId),(unsigned)strlen(signer->HashEncryptionAlgorithm.pszObjId));
    DWORD ids[]={CMSG_TYPE_PARAM,CMSG_CONTENT_PARAM,CMSG_INNER_CONTENT_TYPE_PARAM,
        CMSG_SIGNER_COUNT_PARAM,CMSG_CERT_COUNT_PARAM,CMSG_CRL_COUNT_PARAM,
        CMSG_ENCODED_MESSAGE,CMSG_VERSION_PARAM,CMSG_ENCODED_SIGNER,
        CMSG_SIGNER_AUTH_ATTR_PARAM,CMSG_SIGNER_UNAUTH_ATTR_PARAM,
        CMSG_SIGNER_HASH_ALGORITHM_PARAM,CMSG_ENCRYPTED_DIGEST};
    for (unsigned i=0;i<sizeof(ids)/sizeof(ids[0]);i++) {
        void *param=read_param(msg,ids[i],0,&sz);
        if (param && ids[i]==CMSG_INNER_CONTENT_TYPE_PARAM)
            CHECK(sz>1 && !((char*)param)[sz-1]);
        if (param && ids[i]==CMSG_CONTENT_PARAM)
            printf("QA content tag=%u\n",((BYTE*)param)[0]);
        if (param && ids[i]==CMSG_VERSION_PARAM)
            printf("QA version=%lu\n",*(DWORD *)param);
        if (param && signer) {
            if (ids[i]==CMSG_SIGNER_HASH_ALGORITHM_PARAM) {
                printf("QA digest parameters=%lu\n",((CRYPT_ALGORITHM_IDENTIFIER*)param)->Parameters.cbData);
                CHECK(!strcmp(((CRYPT_ALGORITHM_IDENTIFIER*)param)->pszObjId,signer->HashAlgorithm.pszObjId));
            }
            if (ids[i]==CMSG_SIGNER_AUTH_ATTR_PARAM) check_attrs(param,&signer->AuthAttrs);
            if (ids[i]==CMSG_SIGNER_UNAUTH_ATTR_PARAM) check_attrs(param,&signer->UnauthAttrs);
            if (ids[i]==CMSG_ENCRYPTED_DIGEST)
                CHECK(same(param,sz,signer->EncryptedHash.pbData,signer->EncryptedHash.cbData));
        }
        free(param);
    }
    free(signer);
    CERT_INFO *f=read_param(msg,CMSG_SIGNER_CERT_INFO_PARAM,0,&sz);
    if (f && sz>=sizeof *f) {
        PCCERT_CONTEXT ctx=CertFindCertificateInStore(store,encoding,0,CERT_FIND_SUBJECT_CERT,f,NULL);
        CHECK(ctx!=NULL);
        if (ctx) {
            names(ctx,0); names(ctx,CERT_NAME_ISSUER_FLAG);
            usage(ctx,0);usage(ctx,CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG);
            usage(ctx,CERT_FIND_PROP_ONLY_ENHKEY_USAGE_FLAG);
            BYTE bits[3]={0,0,0x45};
            BOOL b=CertGetIntendedKeyUsage(encoding,ctx->pCertInfo,bits,2);
            CHECK(bits[2]==0x45);
            printf("QA intended ok=%d length=%u\n",b,bits[1]?2u:(unsigned)!!bits[0]);
            CertFreeCertificateContext(ctx);
        }
    } else CHECK(0);
    free(f);
    CHECK(CryptMsgClose(msg));CHECK(CertCloseStore(store,0));
    printf("QA SIGNED-META checks=%u failed=%u\n",checks,failed);
    return failed!=0;
}
