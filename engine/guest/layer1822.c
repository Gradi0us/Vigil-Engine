#include <windows.h>
#include <stdio.h>
int main(void){
 HWND w=CreateWindowExW(WS_EX_LAYERED,L"STATIC",L"VigilQA",WS_POPUP,0,0,32,32,NULL,NULL,NULL,NULL);
 HDC dc=CreateCompatibleDC(NULL);
 BITMAPINFO bi={0}; bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
 bi.bmiHeader.biWidth=32;bi.bmiHeader.biHeight=-32;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
 void *pixels=NULL;HBITMAP bmp=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,NULL,0);
 if(!bmp||!dc||!w||!pixels)return 2;
 HGDIOBJ old=SelectObject(dc,bmp);
 memset(pixels,255,4096);
 SIZE size={32,32}; POINT src={0,0}; BLENDFUNCTION blend={AC_SRC_OVER,0,255,AC_SRC_ALPHA};
 UPDATELAYEREDWINDOWINFO u={sizeof(u),NULL,NULL,&size,dc,&src,0,&blend,ULW_ALPHA,NULL};
 BOOL ok=UpdateLayeredWindowIndirect(w,&u);DWORD err=ok?0:GetLastError();
 u.cbSize=72; BOOL shortok=UpdateLayeredWindowIndirect(w,&u);
 printf("HYPQA size=%u valid=%d error=%lu short=%d\n",(unsigned)sizeof(u),ok,err,shortok);
 SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);DestroyWindow(w);
 return !ok||shortok;
}
