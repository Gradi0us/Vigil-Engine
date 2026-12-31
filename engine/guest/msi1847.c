// Run only inside a disposable Vigil prefix.
#include <windows.h>
#include <msi.h>
#include <stdio.h>
#define GUID_A "{9F90B72A-AD00-41AE-A27F-000000000001}"
#define GUID_B "{9F90B72A-AD00-41AE-A27F-000000000002}"
#define UP "{9F90B72A-AD00-41AE-A27F-000000000003}"
#define INDEX "Software\\Vigil\\Installer\\"
#define CHECK(x) do { if(!(x)){printf("FAIL line %d\n",__LINE__);return 1;} }while(0)
static int put(const char *key,const char *name,const char *value){
 HKEY h;
 if(RegCreateKeyExA(HKEY_LOCAL_MACHINE,key,0,NULL,0,KEY_WRITE|KEY_WOW64_64KEY,NULL,&h,NULL))return 0;
 LONG e=RegSetValueExA(h,name,0,REG_SZ,(const BYTE*)value,(DWORD)strlen(value)+1);
 RegCloseKey(h);return !e;
}
int main(int argc,char **argv){
 if(argc!=2||strcmp(argv[1],"--isolated"))return 2;
 char code[39],val[64];DWORD n=sizeof val;
 CHECK(put(INDEX "Upgrades",UP,GUID_B ";" GUID_A));
 CHECK(put(INDEX "Products\\" GUID_A,"LocalPackage","C:\\test.msi"));
 CHECK(put("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" GUID_A,"DisplayVersion","14.38.33130"));
 CHECK(!MsiEnumRelatedProductsA(UP,0,0,code)&&!strcmp(code,GUID_A));
 CHECK(MsiEnumRelatedProductsA(UP,0,1,code)==259);
 CHECK(MsiEnumRelatedProductsA(UP,1,0,code)==87);
 CHECK(MsiSourceListAddSourceExA(GUID_A,NULL,MSIINSTALLCONTEXT_MACHINE,MSISOURCETYPE_NETWORK,NULL,0)==87);
 CHECK(MsiSourceListAddSourceExA(GUID_B,NULL,MSIINSTALLCONTEXT_MACHINE,MSISOURCETYPE_NETWORK,"C:\\src",0)==1605);
 CHECK(!MsiSourceListAddSourceExA(GUID_A,NULL,MSIINSTALLCONTEXT_MACHINE,MSISOURCETYPE_NETWORK,"C:\\src",0));
 CHECK(!MsiSourceListAddSourceExA(GUID_A,NULL,MSIINSTALLCONTEXT_MACHINE,MSISOURCETYPE_NETWORK,"C:\\src\\",0));
 HKEY key;
 CHECK(!RegOpenKeyExA(HKEY_LOCAL_MACHINE,INDEX "Products\\" GUID_A "\\SourceList\\Net",0,KEY_READ|KEY_WOW64_64KEY,&key));
 CHECK(!RegQueryValueExA(key,"1",NULL,NULL,(BYTE*)val,&n)&&!strcmp(val,"C:\\src\\"));
 n=sizeof val;
 CHECK(RegQueryValueExA(key,"2",NULL,NULL,(BYTE*)val,&n)==ERROR_FILE_NOT_FOUND);
 RegCloseKey(key);
 n=sizeof val;
 CHECK(!MsiGetProductInfoExA(GUID_A,NULL,MSIINSTALLCONTEXT_MACHINE,"VersionString",val,&n)&&!strcmp(val,"14.38.33130"));
 CHECK(MsiGetProductInfoExA(GUID_B,NULL,MSIINSTALLCONTEXT_MACHINE,"VersionString",val,&n)==1605);
 CHECK(MsiGetProductInfoExA(GUID_A,NULL,MSIINSTALLCONTEXT_USERUNMANAGED,"VersionString",val,&n)==1605);
 WCHAR w[39]; n=2;
 CHECK(!MsiEnumRelatedProductsW(L"" UP,0,0,w)&&!wcscmp(w,L"" GUID_A));
 CHECK(MsiGetProductInfoExW(w,NULL,MSIINSTALLCONTEXT_MACHINE,L"VersionString",w,&n)==234&&n==11);
 puts("PASS MSI registration / stale membership / version / scope / buffer");return 0;
}
