#include <windows.h>
#include <d3d11.h>
#include <cstdio>
#include <initializer_list>
int main(){
 for(auto key:{"USERPROFILE","APPDATA","LOCALAPPDATA","ProgramData","SystemRoot","TEMP","ProgramFiles","PUBLIC","SystemDrive","USERDOMAIN","COMPUTERNAME","OS","PROCESSOR_ARCHITECTURE"}){
 char buf[512];DWORD n=GetEnvironmentVariableA(key,buf,sizeof buf);
 printf("QA589 env %s found=%d directory=%d\n",key,n!=0,n&&n<sizeof buf&&GetFileAttributesA(buf)!=INVALID_FILE_ATTRIBUTES);
 }
 for(auto k:{"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion","SYSTEM\\CurrentControlSet\\Services","SOFTWARE\\Microsoft\\Windows\\CurrentVersion"}){
 HKEY h;long e=RegOpenKeyExA(HKEY_LOCAL_MACHINE,k,0,KEY_READ,&h);printf("QA589 registry %s %ld\n",k,e);if(!e)RegCloseKey(h);}
 for(int phase=0;phase<2;++phase){
 if(phase) {
   BYTE data[4]; DWORD len=sizeof(data);
   BOOL ok=CryptStringToBinaryA("YQ==",4,CRYPT_STRING_BASE64,data,&len,NULL,NULL);
   printf("QA589 decode=%d\n",ok && len==1 && data[0]=='a');
 }
 for(auto key:{"RpcSs","EventLog","PlugPlay","AudioSrv","Winmgmt","msiserver","CryptSvc"}){
 SC_HANDLE m=OpenSCManagerA(NULL,NULL,SC_MANAGER_CONNECT);SC_HANDLE s=m?OpenServiceA(m,key,SERVICE_QUERY_STATUS):NULL;
 SERVICE_STATUS st={};BOOL ok=s&&QueryServiceStatus(s,&st);printf("QA589 service %s status=%lu err=%lu\n",key,st.dwCurrentState,ok?0:GetLastError());if(s)CloseServiceHandle(s);if(m)CloseServiceHandle(m);}
 }
 D3D_FEATURE_LEVEL lv[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0};
 for(int i=0;i<3;i++){
 ID3D11Device*d=NULL;ID3D11DeviceContext*c=NULL;D3D_FEATURE_LEVEL got={};
 HRESULT r=D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,0,lv+(i==1),i==2?2:1,D3D11_SDK_VERSION,&d,&got,&c);
 printf("QA589 graphics test=%d hr=%08lx level=%x\n",i,r,got);fflush(stdout);if(c)c->Release();if(d)d->Release();}
}
