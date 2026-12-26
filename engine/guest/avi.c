#include <windows.h>
#include <vfw.h>
#include <stdio.h>
#define CHECK(v) do { if (!(v)) { printf("avi line %d\n",__LINE__); return 1; } } while (0)

static int test(int rle) {
    BYTE data[256]={0};
    DWORD *p=(DWORD*)data;
    DWORD extra=rle?8:0;
    memcpy(data,"RIFF",4); p[1]=228+extra;
    memcpy(data+8,"AVI LIST",8); p[4]=192+extra;
    memcpy(data+20,"hdrlavih",8); p[7]=56;
    p[8]=40000; p[12]=1; p[14]=1; p[16]=2; p[17]=1;
    memcpy(data+88,"LIST",4); p[23]=116+extra;
    memcpy(data+96,"strlstrh",8); p[26]=56;
    memcpy(data+108,rle?"vidsMRLE":"vidsDIB ",8);
    p[32]=1; p[33]=25; p[35]=1; p[40]=0x10002;
    memcpy(data+164,"strf",4); p[42]=40+extra;
    p[43]=40; p[44]=2; p[45]=1; p[46]=1+((rle?8:24)<<16);
    p[47]=rle; p[48]=4; p[51]=rle?2:0;
    if (rle) p[54]=0xff0000;
    BYTE *m=data+212+extra;
    memcpy(m,"LIST",4); m[4]=16;
    memcpy(m+8,rle?"movi00dc":"movi00db",8); m[16]=4;
    if (rle) { m[20]=2; m[21]=1; m[25]=1; m[4]+=2; m[16]+=2; p[48]+=2; p[1]+=2; }
    else { m[22]=255; m[4]+=4; m[16]+=4; p[48]+=4; p[1]+=4; }
    char dir[MAX_PATH],path[MAX_PATH];
    CHECK(GetTempPathA(MAX_PATH,dir) && GetTempFileNameA(dir,"avi",0,path));
    FILE *fp=fopen(path,"wb");
    CHECK(fp && fwrite(data,1,p[1]+8,fp)==p[1]+8 && !fclose(fp));
    PAVIFILE file;
    PAVISTREAM stream;
    CHECK(!AVIFileOpenA(&file,path,OF_READ,NULL));
    CHECK(!AVIFileGetStream(file,&stream,streamtypeVIDEO,0));
    AVIFileRelease(file);
    CHECK(AVIStreamLength(stream)==1 && AVIStreamSampleToTime(stream,1)==40);
    LONG bytes=0,samples=0;
    BYTE buf[8];
    CHECK(!AVIStreamRead(stream,0,1,buf,8,&bytes,&samples));
    CHECK(samples==1 && bytes==(rle?6:8) && !memcmp(buf,m+20,bytes));
    PGETFRAME frames=AVIStreamGetFrameOpen(stream,NULL);
    CHECK(frames);
    BITMAPINFOHEADER *h=AVIStreamGetFrame(frames,0);
    CHECK(h && h->biWidth==2 && h->biHeight==1 && h->biCompression==BI_RGB);
    HDRAWDIB draw=DrawDibOpen();
    HDC dc=CreateCompatibleDC(NULL);
    HBITMAP bm=CreateBitmap(2,1,1,32,NULL);
    CHECK(draw && dc && bm);
    HGDIOBJ prev=SelectObject(dc,bm);
    CHECK(DrawDibDraw(draw,dc,0,0,2,1,h,NULL,0,0,2,1,0));
    CHECK(GetPixel(dc,0,0)==RGB(255,0,0));
    SelectObject(dc,prev); DeleteObject(bm); DeleteDC(dc); DrawDibClose(draw);
    AVIStreamGetFrameClose(frames); AVIStreamRelease(stream);
    CHECK(DeleteFileA(path));
    return 0;
}
int main(void) {
    AVIFileInit();
    int result=test(0) || test(1);
    AVIFileExit();
    return result;
}
