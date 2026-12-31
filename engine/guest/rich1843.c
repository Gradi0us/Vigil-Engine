#include <windows.h>
#include <richedit.h>
#include <stdio.h>
static DWORD CALLBACK feed(DWORD_PTR cookie,LPBYTE b,LONG cap,LONG *got){
    DWORD *calls=(DWORD*)cookie;
    *got=0;
    if((*calls)++==0 && cap>=5){memcpy(b,"Vigil",5);*got=5;}
    return 0;
}
int main(void){
    HMODULE dll=LoadLibraryW(L"riched20.dll");
    if(!dll)return 1;
    HWND w=CreateWindowW(L"RichEdit20W",L"",WS_POPUP|ES_MULTILINE,0,0,240,120,NULL,NULL,GetModuleHandleW(NULL),NULL);
    if(!w)return 2;
    DWORD calls=0;
    EDITSTREAM stream={(DWORD_PTR)&calls,0,feed};
    SendMessageW(w,EM_STREAMIN,SF_TEXT,(LPARAM)&stream);
    WCHAR text[32]={0};GetWindowTextW(w,text,32);
    printf("WOWQA size=%u calls=%lu err=%lu match=%d\n",(unsigned)sizeof stream,calls,stream.dwError,!wcscmp(text,L"Vigil"));
    DestroyWindow(w);FreeLibrary(dll);
    return !calls||stream.dwError||wcscmp(text,L"Vigil");
}
