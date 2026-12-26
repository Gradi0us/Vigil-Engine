#include <windows.h>
#include <wincred.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <stdio.h>
#include <rpc.h>
#include <mscat.h>
#include <urlmon.h>
#define CHECK(e) do { if (!(e)) { printf("misc7 line %d\n",__LINE__); return 1; } } while (0)
typedef LONG (WINAPI *Multi)(HANDLE,HANDLE*,ULONG,BYTE*,ULONG,BYTE*,ULONG,ULONG);
typedef LONG (WINAPI *Process)(HANDLE,ULONG,void*,ULONG,ULONG);
typedef struct { ULONG index,op; BYTE *p; ULONG n; } Operation;
int main(void) {
    WCHAR user[64],domain[64];
    CHECK(!CredUIParseUserNameW(L"LAB\\player",user,64,domain,64));
    CHECK(!wcscmp(user,L"player") && !wcscmp(domain,L"LAB"));
    CHECK(CredUIParseUserNameW(L"player",user,64,domain,64)==ERROR_INVALID_ACCOUNT_NAME);
    CHECK(!CredUIParseUserNameW(L"player@lab",user,64,domain,64));
    CHECK(!wcscmp(user,L"player@lab") && !domain[0]);
    CHECK(!RpcSmEnableAllocate());
    RPC_STATUS status;
    BYTE *mem=RpcSmAllocate(32,&status);
    CHECK(!status && mem);
    mem[31]=1;
    CHECK(!RpcSmFree(mem) && !RpcSmDisableAllocate());
    const char *names[]={"application/x-vigil-one","application/x-vigil-two"};
    CLIPFORMAT ids[2],id;
    CHECK(!RegisterMediaTypes(2,names,ids) && ids[0]!=ids[1]);
    CHECK(!FindMediaType(names[1],&id) && id==ids[1]);
    BYTE left[]="http:example.org",right[]="HTTP:example.org";
    CHECK(!CompareSecurityIds(left,sizeof left-1,right,sizeof right-1,0));
    CHECK(CompareSecurityIds(left,3,right,3,0)==E_INVALIDARG);
    HCATADMIN admin=NULL;
    CATALOG_INFO catalog={0};
    catalog.cbStruct=sizeof catalog;
    CHECK(CryptCATAdminAcquireContext(&admin,NULL,0));
    CHECK(CryptCATAdminResolveCatalogPath(admin,L"vigil-a11.cat",&catalog,0));
    CHECK(wcsstr(catalog.wszCatalogFile,L"\\CatRoot\\{") && wcsstr(catalog.wszCatalogFile,L"}\\vigil-a11.cat"));
    CHECK(CryptCATAdminReleaseContext(admin,0));
    HCRYPTASYNC async=NULL;
    int data=123;
    void *out=NULL;
    char oid[]="1.2.3.4";
    CHECK(!CryptCreateAsyncHandle(0,&async) && GetLastError()==ERROR_CALL_NOT_IMPLEMENTED);
    CHECK(!CryptSetAsyncParam(async,oid,&data,NULL) && GetLastError()==ERROR_CALL_NOT_IMPLEMENTED);
    CHECK(!CryptGetAsyncParam(async,oid,&out,NULL) && GetLastError()==ERROR_CALL_NOT_IMPLEMENTED);
    CHECK(!CryptCloseAsyncHandle(async) && GetLastError()==ERROR_CALL_NOT_IMPLEMENTED);
    HMODULE lib=LoadLibraryA("bcrypt.dll");
    Multi create=(Multi)(void*)GetProcAddress(lib,"BCryptCreateMultiHash");
    Process process=(Process)(void*)GetProcAddress(lib,"BCryptProcessMultiOperations");
    CHECK(create && process);
    BCRYPT_ALG_HANDLE alg;
    HANDLE hash;
    BYTE a[32],b[32],abc[]="abc";
    Operation ops[]={{0,1,abc,3},{1,1,abc,1},{1,1,abc+1,2},{0,2,a,32},{1,2,b,32}};
    CHECK(!BCryptOpenAlgorithmProvider(&alg,L"SHA256",NULL,0x40));
    ULONG lengths[2],size;
    CHECK(!BCryptGetProperty(alg,L"MultiObjectLength",(BYTE*)lengths,sizeof lengths,&size,0));
    CHECK(size==sizeof lengths && lengths[1]>0);
    CHECK(!create(alg,&hash,2,NULL,0,NULL,0,0));
    CHECK(!process(hash,1,ops,sizeof ops,0));
    CHECK(!memcmp(a,b,32) && a[0]==0xba && a[31]==0xad);
    CHECK(!process(hash,1,ops,sizeof ops,0) && !memcmp(a,b,32) && a[0]==0xba);
    CHECK(!BCryptDestroyHash(hash) && !BCryptCloseAlgorithmProvider(alg,0));
    return 0;
}
