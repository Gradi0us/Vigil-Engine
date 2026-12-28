#include <windows.h>
#include <stdio.h>
typedef struct { UINT version; void *debug; BOOL noThread, noCodecs; } Input;
typedef struct { int (WINAPI *hook)(ULONG_PTR*); void (WINAPI *unhook)(ULONG_PTR); } Output;
int main(void) {
 HMODULE m=LoadLibraryW(L"gdiplus.dll");
 if(!m)return 1;
 int (WINAPI *start)(ULONG_PTR*,const Input*,Output*)=(void*)GetProcAddress(m,"GdiplusStartup");
 void (WINAPI *stop)(ULONG_PTR)=(void*)GetProcAddress(m,"GdiplusShutdown");
 if(!start||!stop)return 2;
 for(int j=0;j<2;j++){
    Input in={1,NULL,j,FALSE}; Output out={0};
    ULONG_PTR token=0, notify=0;
    if(start(&token,&in,j?&out:NULL))return 3;
    if(j){
        if(!out.hook||!out.unhook||out.hook(&notify))return 4;
        out.unhook(notify);
    }
    stop(token);
 }
 puts("WOWQA GDI+ startup/hook/unhook/shutdown passed");
 FreeLibrary(m);
 return 0;
}
