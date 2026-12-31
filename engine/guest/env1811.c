#include <windows.h>
#include <stdio.h>
static void query(const char *name,unsigned n,unsigned which) {
    char buf[32]={0};
    SetLastError(12345);
    DWORD got=GetEnvironmentVariableA(name,buf,n);
    DWORD err=GetLastError();
    printf("CASE env.%u.%u %lu-%lu-%d\n",which,n,got,err,buf[0]);
}
int main(void) {
    const char *key="VIGIL_1811_TEST_4981";
    const char *values[]={NULL,"","abc"};
    for(unsigned i=0;i<3;i++){
        if(!SetEnvironmentVariableA(key,values[i]))return 1;
        for(unsigned n=0;n<5;n++)query(key,n,i);
    }
    if(!SetEnvironmentVariableA(key,NULL))return 2;
    char sub[100],absent[130];
    sprintf(sub,"VigilTest1811-%lu",GetCurrentProcessId());
    sprintf(absent,"%s\\test.ini",sub);
    for(unsigned j=0;j<2;j++){
        HANDLE f=CreateFileA(absent,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        DWORD e=GetLastError();
        if(f!=INVALID_HANDLE_VALUE){CloseHandle(f);return 3;}
        printf("CASE path.%u %lu\n",j,e);
        if(!j && !CreateDirectoryA(sub,NULL))return 4;
    }
    return RemoveDirectoryA(sub)?0:5;
}
