// Cross-check the Video for Windows ABI and RLE8 round trips with the host.
#include <windows.h>
#include <vfw.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#define MRLE mmioFOURCC('m','r','l','e')
#define CHECK(expr) do { if (!(expr)) { printf("VFW fail line=%d %s\n",__LINE__,#expr); return 1; } ++passed; } while (0)
static unsigned passed;
typedef struct { BITMAPINFOHEADER h; RGBQUAD colors[256]; } Format;
static int roundtrip(HIC encode, HIC decode, unsigned w, unsigned h, int vigilant) {
    Format input={0}, compressed={0}, plain={0};
    BITMAPINFOHEADER *src=&input.h, *dst=&compressed.h, *back=&plain.h;
    DWORD step=(w+3u)&~3u, n=step*h;
    src->biSize=sizeof(*src); src->biWidth=w; src->biHeight=h;
    src->biPlanes=1; src->biBitCount=8; src->biSizeImage=n; src->biClrUsed=256;
    for (int i=0;i<256;i++) input.colors[i]=(RGBQUAD){(BYTE)i,(BYTE)i,(BYTE)i,0};
    CHECK(ICCompressQuery(encode,src,NULL)==ICERR_OK);
    DWORD hdr=ICCompressGetFormatSize(encode,src);
    CHECK(hdr>=sizeof(*src) && hdr<=sizeof(Format));
    CHECK(ICCompressGetFormat(encode,src,dst)==ICERR_OK);
    CHECK(dst->biCompression==BI_RLE8 && dst->biBitCount==8 && dst->biWidth==(LONG)w);
    CHECK(ICCompressQuery(encode,src,dst)==ICERR_OK);
    DWORD cap=ICCompressGetSize(encode,src,dst);
    CHECK(cap && cap<1024*1024);
    BYTE *image=calloc(1,n+16),*rle=calloc(1,cap+32),*rebuilt=calloc(1,n+16);
    CHECK(image && rle && rebuilt);
    memset(image+n,0x55,16); memset(rle+cap,0x66,32); memset(rebuilt+n,0x77,16);
    for (unsigned y=0;y<h;y++) for (unsigned x=0;x<w;x++)
        image[y*step+x]=(BYTE)(y%3==0?(x*13+y*19):y%3==1?42:x/2);
    CHECK(ICCompressBegin(encode,src,dst)==ICERR_OK);
    DWORD ck=0,flags=0;
    dst->biSizeImage=cap;
    DWORD rc=ICCompress(encode,ICCOMPRESS_KEYFRAME,dst,rle,src,image,&ck,&flags,0,0,ICQUALITY_HIGH,NULL,NULL);
    printf("size=%ux%u cap=%lu compressed=%lu flags=%lx code=%lu\n",w,h,cap,dst->biSizeImage,flags,rc);
    CHECK(rc==ICERR_OK && dst->biSizeImage && dst->biSizeImage<=cap && (flags&AVIIF_KEYFRAME));
    CHECK(ICCompressEnd(encode)==ICERR_OK);
    CHECK(ICDecompressGetFormat(decode,dst,back)==ICERR_OK);
    CHECK(back->biBitCount==8 && back->biCompression==BI_RGB && back->biHeight==(LONG)h);
    CHECK(ICDecompressQuery(decode,dst,back)==ICERR_OK);
    CHECK(ICDecompressBegin(decode,dst,back)==ICERR_OK);
    CHECK(ICDecompress(decode,0,dst,rle,back,rebuilt)==ICERR_OK);
    for(unsigned y=0;y<h;y++) {
        for(unsigned x=0;x<w;x++) if(image[y*step+x]!=rebuilt[y*step+x]) {
            printf("pixel (%u,%u) expected=%u got=%u\n",x,y,image[y*step+x],rebuilt[y*step+x]);
            break;
        }
        CHECK(!memcmp(image+y*step,rebuilt+y*step,w));
    }
    if (vigilant) {
        DWORD actual=dst->biSizeImage;
        dst->biSizeImage=1;
        CHECK(ICDecompress(decode,0,dst,rle,back,rebuilt)!=ICERR_OK);
        dst->biSizeImage=actual;
        CHECK(ICDecompress(decode,0,dst,rle,back,rebuilt)==ICERR_OK);
        CHECK(ICCompressBegin(encode,src,dst)==ICERR_OK);
        dst->biSizeImage=1; rle[1]=0x7a;
        CHECK(ICCompress(encode,ICCOMPRESS_KEYFRAME,dst,rle,src,image,&ck,&flags,0,0,ICQUALITY_DEFAULT,NULL,NULL)!=ICERR_OK && rle[1]==0x7a);
        CHECK(ICCompressEnd(encode)==ICERR_OK);
    }
    for(unsigned i=0;i<16;i++) CHECK(image[n+i]==0x55 && rebuilt[n+i]==0x77 && rle[cap+i]==0x66);
    CHECK(ICDecompressEnd(decode)==ICERR_OK);
    free(image); free(rle); free(rebuilt);
    return 0;
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
#ifdef VFW_VERIFY_BOUNDS
    const int vig=1;  // malformed packets only in the instrumented Vigil lab
#else
    const int vig=0;
#endif
    ICINFO inf={0}; inf.dwSize=sizeof(inf);
    printf("abi ICINFO=%u ICCOMPRESS=%u data=%u flags=%u ICDECOMPRESS=%u MSG=%x\n",
        (unsigned)sizeof inf,(unsigned)sizeof(ICCOMPRESS),(unsigned)offsetof(ICCOMPRESS,lpbiOutput),
        (unsigned)offsetof(ICCOMPRESS,lpdwFlags),(unsigned)sizeof(ICDECOMPRESS),ICM_COMPRESS);
    CHECK(ICInfo(ICTYPE_VIDEO,MRLE,&inf));
    CHECK(!ICOpen(ICTYPE_VIDEO,mmioFOURCC('x','y','?','?'),ICMODE_COMPRESS));
    HIC h=ICOpen(ICTYPE_VIDEO,MRLE,ICMODE_COMPRESS);
    HIC decoder=ICOpen(ICTYPE_VIDEO,MRLE,ICMODE_DECOMPRESS);
    CHECK(h && decoder);
    LRESULT s=ICGetInfo(h,&inf,sizeof inf);
    printf("ICInfo size=%lld type=%lx code=%lx flags=%lx\n",(long long)s,inf.fccType,inf.fccHandler,inf.dwFlags);
    CHECK(s>0 && inf.fccType==ICTYPE_VIDEO);
    CHECK(!roundtrip(h,decoder,64,8,vig));
    CHECK(!roundtrip(h,decoder,303,9,vig));
    if (vig) {
        CHECK(!roundtrip(h,decoder,1,1,vig));
        CHECK(!roundtrip(h,decoder,2,3,vig));
        CHECK(!roundtrip(h,decoder,257,5,vig));
    }
    CHECK(ICClose(h)==ICERR_OK && ICClose(decoder)==ICERR_OK);
    if (vig) { CHECK(ICClose(h)!=ICERR_OK); CHECK(!ICOpen(ICTYPE_VIDEO,MRLE,100)); }
    printf("VFW PASS checks=%u bounds=%d\n",passed,vig);
    return 0;
}
