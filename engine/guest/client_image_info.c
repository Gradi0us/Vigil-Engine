// Inspect public version and embedded application manifest through Win32.
// The input file is data only. Never start it or request a privilege change.
// x86_64-w64-mingw32-gcc -O2 -static -municode client_image_info.c -lversion
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef QA_INPUT
#define QA_INPUT L"sample.bin"
#endif

static int checks, errors;
#define CHECK(x) do { ++checks; if (!(x)) { printf("ERR image line=%d err=%lu\n",__LINE__, GetLastError()); ++errors; } } while (0)
static void version(const wchar_t *file) {
    DWORD unused=77;
    DWORD n=GetFileVersionInfoSizeW(file,&unused);
    printf("QA image version present=%d size=%lu err=%lu\n",!!n,n,n?0:GetLastError());
#ifdef QA_HAS_VERSION
    CHECK(n!=0);
#endif
    if (!n) return;
    CHECK(n<=(4u<<20));
    if (n>(4u<<20))return;
    BYTE *buf=calloc(1,n+8);
    CHECK(buf!=NULL);
    if (!buf)return;
    buf[n]=0x77;
    CHECK(GetFileVersionInfoW(file,0,n,buf) && buf[n]==0x77);
    VS_FIXEDFILEINFO *info=NULL;
    UINT size=0;
    CHECK(VerQueryValueW(buf,L"\\",(void **)&info,&size) && info &&
          size==sizeof *info && info->dwSignature==VS_FFI_SIGNATURE);
    if(info && size==sizeof *info)printf("QA image fixed type=%lu size=%u\n",info->dwFileType,size);
    free(buf);
}

static DWORD read_level(HANDLE context) {
    SIZE_T n=0;
    DWORD data[4]={0xffffffff,0xffffffff,0xffffffff,0xfeedface};
    CHECK(!QueryActCtxW(0,context,NULL,5,NULL,0,&n) && GetLastError()==ERROR_INSUFFICIENT_BUFFER && n==12);
    CHECK(QueryActCtxW(0,context,NULL,5,data,sizeof data,&n) && n==12);
    CHECK(data[0]==0 && data[1]<=3 && data[2]<=1 && data[3]==0xfeedface);
    return data[1];
}
int wmain(int argc,wchar_t **argv) {
    setvbuf(stdout,NULL,_IONBF,0);
    const wchar_t *file=argc>1 ? argv[1]: QA_INPUT;
    DWORD own=read_level(NULL);
    version(file);
    ACTCTXW wide={.cbSize=sizeof(wide),.dwFlags=ACTCTX_FLAG_RESOURCE_NAME_VALID,
                  .lpSource=file,.lpResourceName=MAKEINTRESOURCEW(1)};
    HANDLE h=CreateActCtxW(&wide);
    DWORD wide_err=h==INVALID_HANDLE_VALUE?GetLastError():0;
    printf("QA image wide opened=%d err=%lu\n",h!=INVALID_HANDLE_VALUE,wide_err);
#ifdef QA_NO_RESOURCE
    CHECK(h==INVALID_HANDLE_VALUE && wide_err==ERROR_RESOURCE_DATA_NOT_FOUND);
#else
    CHECK(h!=INVALID_HANDLE_VALUE);
#endif
    DWORD level=99;
    if (h!=INVALID_HANDLE_VALUE) {
        level=read_level(h);
        ReleaseActCtx(h);
        CHECK(read_level(NULL)==own);
    }
    char path[MAX_PATH*4];
    CHECK(WideCharToMultiByte(CP_ACP,0,file,-1,path,sizeof path,NULL,NULL)>0);
    ACTCTXA ansi={.cbSize=sizeof(ansi),.dwFlags=ACTCTX_FLAG_RESOURCE_NAME_VALID,
                  .lpSource=path,.lpResourceName=MAKEINTRESOURCEA(1)};
    h=CreateActCtxA(&ansi);
    DWORD ansi_err=h==INVALID_HANDLE_VALUE?GetLastError():0;
    printf("QA image ansi opened=%d err=%lu\n",h!=INVALID_HANDLE_VALUE,ansi_err);
#ifdef QA_NO_RESOURCE
    CHECK(h==INVALID_HANDLE_VALUE && ansi_err==ERROR_RESOURCE_DATA_NOT_FOUND);
#else
    CHECK(h!=INVALID_HANDLE_VALUE);
#endif
    if (h!=INVALID_HANDLE_VALUE) {
        CHECK(read_level(h)==level);
        ReleaseActCtx(h);
    }
    wide.lpResourceName=MAKEINTRESOURCEW(63325);
    h=CreateActCtxW(&wide);
    DWORD absent=h==INVALID_HANDLE_VALUE?GetLastError():0;
    printf("QA image absent opened=%d error=%lu\n",h!=INVALID_HANDLE_VALUE,absent);
#ifdef QA_NO_RESOURCE
    CHECK(h==INVALID_HANDLE_VALUE && absent==ERROR_RESOURCE_DATA_NOT_FOUND);
#else
    CHECK(h==INVALID_HANDLE_VALUE && absent==ERROR_RESOURCE_NAME_NOT_FOUND);
#endif
    if(h!=INVALID_HANDLE_VALUE)ReleaseActCtx(h);
    CHECK(read_level(NULL)==own);
#ifdef QA_EXPECTED_LEVEL
    CHECK(level==QA_EXPECTED_LEVEL);
#endif
    printf("QA image level=%lu checks=%d errors=%d\n",level,checks,errors);
    return !!errors;
}
