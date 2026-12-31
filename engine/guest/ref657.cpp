#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <stdio.h>
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"mfplat.lib")
#pragma comment(lib,"mfreadwrite.lib")
#pragma comment(lib,"mfuuid.lib")

using Microsoft::WRL::ComPtr;
static const BYTE movie[]={
#include "ref657_sample.inc"
};
#define TRY(x) do {HRESULT hr_=(x); if(FAILED(hr_)){printf("FAIL line=%d hr=%08lx\n",__LINE__,(unsigned long)hr_); return 1;}} while(0)
static int decode(const wchar_t *file) {
    ComPtr<IMFSourceReader> r;
    TRY(MFCreateSourceReaderFromURL(file,nullptr,&r));
    constexpr DWORD stream=static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    ComPtr<IMFMediaType> mt;
    TRY(MFCreateMediaType(&mt));
    TRY(mt->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
    TRY(mt->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
    TRY(r->SetCurrentMediaType(stream,nullptr,mt.Get()));
    ComPtr<IMFMediaType> actual;
    TRY(r->GetCurrentMediaType(stream,&actual));
    UINT32 w=0,h=0;
    TRY(MFGetAttributeSize(actual.Get(),MF_MT_FRAME_SIZE,&w,&h));
    if(w!=64 || h!=64)return 2;
    int frames=0;
    bool eos=false;
    for(int i=0;i<16&&!eos;i++){
        DWORD index=0,flags=0;
        LONGLONG pts=-1;
        ComPtr<IMFSample> sample;
        TRY(r->ReadSample(stream,0,&index,&flags,&pts,&sample));
        if(flags&MF_SOURCE_READERF_ERROR)return 3;
        eos=(flags&MF_SOURCE_READERF_ENDOFSTREAM)!=0;
        if(!sample)continue;
        if(frames>=3 || pts!=2000000LL*frames)return 4;
        ComPtr<IMFMediaBuffer> b;
        TRY(sample->ConvertToContiguousBuffer(&b));
        BYTE *bytes=nullptr;
        DWORD capacity=0,used=0;
        TRY(b->Lock(&bytes,&capacity,&used));
        const int expected[]={32,112,208};
        bool ok=bytes && used>=6144;
        for(int x=0;ok&&x<64;x++)ok=abs(bytes[x]-expected[frames])<=3;
        TRY(b->Unlock());
        if(!ok)return 5;
        ++frames;
    }
    if(!eos||frames!=3)return 6;
    puts("QA657 h264=1 nv12=1 frames=3 gray_samples=192 timestamps=3 eof=1");
    return 0;
}

int main(){
    wchar_t dir[MAX_PATH],file[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir),written=0;
    if(!n||n>MAX_PATH-58)return 7;
    swprintf_s(file,MAX_PATH,L"%lsvg657-%lu-%llu.mp4",dir,GetCurrentProcessId(),GetTickCount64());
    HANDLE f=CreateFileW(file,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE)return 8;
    bool ok=WriteFile(f,movie,sizeof(movie),&written,nullptr)&&written==sizeof(movie);
    CloseHandle(f);
    int status=9;
    if(ok && SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))){
        if(SUCCEEDED(MFStartup(MF_VERSION))){
            status=decode(file);
            MFShutdown();
        }
        CoUninitialize();
    }
    if(!DeleteFileW(file))return 10;
    if(status)printf("FAIL stage=%d\n",status);
    return status;
}
