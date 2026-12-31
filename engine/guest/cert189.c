#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#pragma comment(lib,"crypt32.lib")
#define CHECK(x) do { if (!(x)) {printf("FAIL line=%d err=%08lx\n",__LINE__,GetLastError());return 1;} }while(0)
int main(void) {
    DWORD enc=0, type=0, fmt=0, count=0, cb=4, kind=0;
    HCERTSTORE store=NULL;
    HCRYPTMSG msg=NULL;
    CHECK(CryptQueryObject(CERT_QUERY_OBJECT_FILE,L"sample.bin",
          CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,CERT_QUERY_FORMAT_FLAG_BINARY,0,
          &enc,&type,&fmt,&store,&msg,NULL));
    CHECK(type==10 && fmt==1 && msg && store);
    CHECK(CertCloseStore(store,0));
    CHECK(CryptMsgGetParam(msg,CMSG_TYPE_PARAM,0,&kind,&cb) && kind==CMSG_SIGNED);
    CHECK(CryptMsgGetParam(msg,CMSG_CERT_COUNT_PARAM,0,&count,&cb) && count);
    CHECK(CryptMsgGetParam(msg,CMSG_CERT_PARAM,0,NULL,&cb) && cb>32);
    DWORD signers=0, n=4, m=0;
    CHECK(CryptMsgGetParam(msg,CMSG_SIGNER_COUNT_PARAM,0,&signers,&n) && signers);
    CHECK(!CryptMsgGetParam(msg,CMSG_SIGNER_INFO_PARAM,signers,NULL,&n));
    CHECK(CryptMsgGetParam(msg,CMSG_SIGNER_INFO_PARAM,0,NULL,&n) && n>=sizeof(CMSG_SIGNER_INFO));
    CHECK(CryptMsgGetParam(msg,CMSG_SIGNER_CERT_INFO_PARAM,0,NULL,&m) && m>=sizeof(CERT_INFO));
    CMSG_SIGNER_INFO *s=malloc(n);
    CERT_INFO *i=malloc(m);
    CHECK(s && i);
    DWORD shortbuf=1;
    CHECK(!CryptMsgGetParam(msg,CMSG_SIGNER_INFO_PARAM,0,s,&shortbuf) && GetLastError()==ERROR_MORE_DATA);
    CHECK(CryptMsgGetParam(msg,CMSG_SIGNER_INFO_PARAM,0,s,&n));
    CHECK(CryptMsgGetParam(msg,CMSG_SIGNER_CERT_INFO_PARAM,0,i,&m));
    CHECK(CryptMsgClose(msg));
    CHECK(s->Issuer.cbData && s->Issuer.cbData==i->Issuer.cbData && !memcmp(s->Issuer.pbData,i->Issuer.pbData,i->Issuer.cbData));
    CHECK(s->SerialNumber.cbData && s->SerialNumber.cbData==i->SerialNumber.cbData && !memcmp(s->SerialNumber.pbData,i->SerialNumber.pbData,i->SerialNumber.cbData));
    CHECK(s->EncryptedHash.cbData && s->HashAlgorithm.pszObjId && s->HashEncryptionAlgorithm.pszObjId);
    printf("CASE signers=%lu version=%lu hash=%s issuer=%lu serial=%lu digest=%lu attrs=%lu unauth=%lu\n",
           signers,s->dwVersion,s->HashAlgorithm.pszObjId,s->Issuer.cbData,s->SerialNumber.cbData,
           s->EncryptedHash.cbData,s->AuthAttrs.cAttr,s->UnauthAttrs.cAttr);
    free(i); free(s);
    CHECK(!CryptQueryObject(CERT_QUERY_OBJECT_FILE,L"sample.bin",
          CERT_QUERY_CONTENT_FLAG_CERT,CERT_QUERY_FORMAT_FLAG_BINARY,0,NULL,NULL,NULL,NULL,NULL,NULL));
    printf("PASS embedded certificates=%lu first=%lu\n",count,cb);
}
