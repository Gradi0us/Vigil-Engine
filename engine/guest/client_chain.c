// Compare enumeration and searches in composite certificate stores. Only
// transient memory stores are written. No keys, names, URL or DER are logged.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
static int failed;
#define CHECK(x) do { if (!(x)) { printf("chain fail line=%d err=%lx\n",__LINE__,GetLastError());failed++; } } while(0)
static int count(HCERTSTORE store,DWORD how,const void *pattern,int limit) {
    PCCERT_CONTEXT x=NULL;
    int got=0;
    for (;;) {
        x=how==~0u?CertEnumCertificatesInStore(store,x):
           CertFindCertificateInStore(store,X509_ASN_ENCODING,0,how,pattern,x);
        if (!x) { CHECK(GetLastError()==CRYPT_E_NOT_FOUND); break; }
        if (++got>limit) { CertFreeCertificateContext(x); return -1; }
    }
    return got;
}
static void run(HCERTSTORE cs,PCCERT_CONTEXT sample,const char *kind,int want) {
    int n=count(cs,~0u,NULL,16), by_name=count(cs,CERT_FIND_SUBJECT_NAME,&sample->pCertInfo->Subject,16);
    int existing=count(cs,CERT_FIND_EXISTING,sample,16);
    printf("chain %s all=%d subject=%d existing=%d\n",kind,n,by_name,existing);
    if(want>0) CHECK(n==want && by_name==want && existing==want);
    CHECK(n>=0 && by_name>=0 && existing>=0);
}
static HCERTSTORE mem(PCCERT_CONTEXT c) {
    HCERTSTORE s=CertOpenStore(CERT_STORE_PROV_MEMORY,0,0,0,NULL);
    CHECK(s && CertAddCertificateContextToStore(s,c,CERT_STORE_ADD_ALWAYS,NULL));
    return s;
}
static HCERTSTORE coll(void) { return CertOpenStore(CERT_STORE_PROV_COLLECTION,0,0,0,NULL); }
static void interleave(HCERTSTORE store) {
    HCERTSTORE copy = CertDuplicateStore(store);
    CHECK(copy != NULL);
    if (!copy) return;
    PCCERT_CONTEXT a = NULL, b = NULL;
    for (int i=0;i<3;i++) {
        a=CertEnumCertificatesInStore(store,a);
        b=CertEnumCertificatesInStore(copy,b);
        CHECK(a && b);
        if (!a || !b) break;
        PCCERT_CONTEXT pinned=CertDuplicateCertificateContext(a);
        CHECK(pinned==a);
        if (pinned) CertFreeCertificateContext(pinned);
    }
    if (a) a=CertEnumCertificatesInStore(store,a);
    if (b) b=CertEnumCertificatesInStore(copy,b);
    CHECK(!a && !b);
    if (a) CertFreeCertificateContext(a);
    if (b) CertFreeCertificateContext(b);
    CertCloseStore(copy,0);
}
static void delete_from_temporary(PCCERT_CONTEXT c) {
    HCERTSTORE tmp=mem(c), list=coll();
    CHECK(CertAddStoreToCollection(list,tmp,CERT_PHYSICAL_STORE_ADD_ENABLE_FLAG,0));
    PCCERT_CONTEXT item=CertEnumCertificatesInStore(list,NULL);
    PCCERT_CONTEXT held=item?CertDuplicateCertificateContext(item):NULL;
    CHECK(item && CertDeleteCertificateFromStore(item));
    int left=count(tmp,~0u,NULL,4);
    printf("chain after-delete left=%d\n",left);
    CHECK(!left && held && held->cbCertEncoded==c->cbCertEncoded);
    if(held) CertFreeCertificateContext(held);
    CertCloseStore(list,0); CertCloseStore(tmp,0);
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    HCERTSTORE root=CertOpenStore(CERT_STORE_PROV_SYSTEM_W,0,0,CERT_SYSTEM_STORE_LOCAL_MACHINE|CERT_STORE_OPEN_EXISTING_FLAG|CERT_STORE_READONLY_FLAG,L"ROOT");
    PCCERT_CONTEXT c=root?CertEnumCertificatesInStore(root,NULL):NULL;
    if(!c){printf("chain no-root err=%lx\n",GetLastError());return 2;}
    HCERTSTORE a=mem(c),b=mem(c),s=coll(),nested=coll();
    CHECK(CertAddStoreToCollection(s,a,0,0));
    CHECK(CertAddStoreToCollection(s,b,0,0));
    run(s,c,"distinct",2);
    CHECK(CertAddStoreToCollection(s,a,0,0));
    run(s,c,"same-store",3);
    interleave(s);
    CertRemoveStoreFromCollection(s,a);
    run(s,c,"removed",2);
    CHECK(CertAddStoreToCollection(nested,s,0,0));
    CHECK(CertAddStoreToCollection(nested,b,0,0));
    run(nested,c,"nested",3);
    interleave(nested);
    CertCloseStore(nested,0); CertCloseStore(s,0); CertCloseStore(a,0); CertCloseStore(b,0);
    DWORD flags[]={CERT_SYSTEM_STORE_LOCAL_MACHINE,CERT_SYSTEM_STORE_LOCAL_MACHINE_GROUP_POLICY,
                   CERT_SYSTEM_STORE_CURRENT_USER_GROUP_POLICY,CERT_SYSTEM_STORE_LOCAL_MACHINE_ENTERPRISE};
    HCERTSTORE roots=coll();
    CHECK(roots!=NULL);
    for (unsigned i=0;i<sizeof(flags)/sizeof(flags[0]);++i) {
        HCERTSTORE other=CertOpenStore(CERT_STORE_PROV_SYSTEM_REGISTRY_W,0,0,
            flags[i]|CERT_STORE_READONLY_FLAG|CERT_STORE_OPEN_EXISTING_FLAG,L"ROOT");
        if(other){CHECK(CertAddStoreToCollection(roots,other,0,0));CertCloseStore(other,0);}
    }
    int found=count(roots,CERT_FIND_SUBJECT_NAME,&c->pCertInfo->Subject,32);
    printf("chain system-sources subject=%d\n",found);
    CHECK(found>=0);
    CertCloseStore(roots,0);
    delete_from_temporary(c);
    CertFreeCertificateContext(c); CertCloseStore(root,0);
    printf("QA composite chain errors=%d\n",failed);
    return failed!=0;
}
