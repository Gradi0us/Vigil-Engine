#include <windows.h>
#include <stdio.h>

int main(void) {
    WCHAR text[1024], *leaf = NULL;
    char ansi[64];
    const WCHAR *inputs[] = {L"", L" ", L"C:\\", L"C:\\Windows\\..\\Windows\\", L"C:\\Vigil\\..\\Game\\config.ini", L"C:\\Vigil\\Game\\.", L"C:\\Vigil\\Game\\.."};
    for (unsigned i=0; i<sizeof inputs/sizeof *inputs; ++i) {
        SetLastError(555); leaf=NULL;
        DWORD n=GetFullPathNameW(inputs[i],1024,text,&leaf);
        DWORD err=GetLastError();
        printf("QA610 path%u n=%lu err=%lu leaf=%ld\n",i,n,n?0:err,(long)(leaf?leaf-text:-1));
    }
    if (!SetEnvironmentVariableW(L"VIGIL_QA610", L"ABcd")) return 1;
    for (DWORD cap=0;cap<=6;cap++) {
        text[0]=L'?'; ansi[0]='?';
        DWORD w=ExpandEnvironmentStringsW(L"%vigil_qa610%",text,cap);
        DWORD a=ExpandEnvironmentStringsA("%vigil_qa610%",ansi,cap);
        printf("QA610 expand%lu W=%lu A=%lu\n",cap,w,a);
    }
    const WCHAR *keys[]={L"VIGIL_QA610",L"VIGIL_QA610_MISSING",L""};
    for(unsigned i=0;i<3;i++){
        SetLastError(555);
        DWORD n=GetEnvironmentVariableW(keys[i],text,1024);
        DWORD err=GetLastError();
        printf("QA610 env%u n=%lu err=%lu\n",i,n,n?0:err);
    }
    SetEnvironmentVariableW(L"VIGIL_QA610",NULL);
    const WCHAR *files[]={L"",L"Vigil610Missing",L"Vigil610Missing\\ghost.exe",L"C:\\Windows\\",L"C:\\Windows"};
    for (unsigned i=0;i<5;i++){
        SetLastError(555);leaf=NULL;
        DWORD n=SearchPathW(L"C:\\Windows",files[i],NULL,1024,text,&leaf);
        DWORD err=GetLastError();
        printf("QA610 search%u n=%lu err=%lu\n",i,n,n?0:err);
    }
    return 0;
}
