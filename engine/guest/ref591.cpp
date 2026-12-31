#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include <initializer_list>
int main(){
 setvbuf(stdout,NULL,_IONBF,0);
 for(auto name:{L"%USERPROFILE%",L"%LOCALAPPDATA%",L"%USERPROFILE%\\AppData\\LocalLow",L"%APPDATA%",L"%ProgramData%",L"%TEMP%",L"C:\\Windows\\Temp",L"C:\\Windows\\System32\\drivers",L"C:\\Windows\\System32\\drivers\\etc",L"C:\\Windows\\System32\\config",L"C:\\Windows\\System32\\wbem"}){
 wchar_t p[512]={};ExpandEnvironmentStringsW(name,p,512);
 HANDLE h=CreateFileW(p,0,7,NULL,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,NULL);
 DWORD err=h==INVALID_HANDLE_VALUE?GetLastError():0;
 printf("QA591 %ls %lu\n",name,err);
 if(!err)CloseHandle(h);
 }
 WSADATA w; if(WSAStartup(MAKEWORD(2,2),&w))return 1;
 SOCKET l=socket(AF_INET,SOCK_STREAM,0),s=socket(AF_INET,SOCK_STREAM,0);
 sockaddr_in a={};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 int n=sizeof(a);u_long nb=1;
 if(bind(l,(sockaddr*)&a,n)||getsockname(l,(sockaddr*)&a,&n)||listen(l,1)||ioctlsocket(s,FIONBIO,&nb))return 2;
 int r=connect(s,(sockaddr*)&a,n);printf("QA591 connect %d %d\n",r,WSAGetLastError());
 timeval tv={2,0};fd_set wr,ex;FD_ZERO(&wr);FD_ZERO(&ex);FD_SET(s,&wr);FD_SET(s,&ex);
 r=select(0,NULL,&wr,&ex,&tv);printf("QA591 select %d %d %d %d\n",r,wr.fd_count,ex.fd_count,WSAGetLastError());
 if(!wr.fd_count)return 3;
 SOCKET peer=accept(l,NULL,NULL);int e=-1;n=sizeof(e);r=getsockopt(s,SOL_SOCKET,SO_ERROR,(char*)&e,&n);
 printf("QA591 so_err %d %d %d\n",r,e,WSAGetLastError());
 char b[8];r=recv(s,b,sizeof b,0);printf("QA591 pending %d %d\n",r,WSAGetLastError());
 r=send(s,"x",1,0);printf("QA591 send %d %d\n",r,WSAGetLastError());
 if(r!=1)return 4;
 recv(peer,b,1,0);send(peer,"y",1,0);shutdown(peer,SD_SEND);
 for(int i=0;i<2;i++){
 fd_set rd;FD_ZERO(&rd);FD_SET(s,&rd);timeval t={2,0};if(select(0,&rd,NULL,NULL,&t)!=1)return 5;
 WSASetLastError(10035);r=recv(s,b,1,0);printf("QA591 recv%d %d %d\n",i,r,WSAGetLastError());}
 closesocket(s);closesocket(peer);closesocket(l);WSACleanup();return 0;
}
