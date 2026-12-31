#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <stdio.h>
#include <initializer_list>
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
    // The fixture is all-intra at 5 fps. Each seek lands on a key frame.
    GUID subtype={};
    TRY(actual->GetGUID(MF_MT_SUBTYPE,&subtype));
    if(!IsEqualGUID(subtype,MFVideoFormat_NV12))return 11;
    constexpr int expected[]={32,112,208};
    int samples=0, ends=0;
    auto read = [&](int frame)->int {
        for(int i=0;i<16;i++){
            DWORD index=0,flags=0;
            LONGLONG pts=-1;
            ComPtr<IMFSample> sample;
            TRY(r->ReadSample(stream,0,&index,&flags,&pts,&sample));
            if(flags&MF_SOURCE_READERF_ERROR)return 3;
            if(flags&MF_SOURCE_READERF_ENDOFSTREAM){
                if(frame!=3 || sample)return 4;
                ++ends;
                return 0;
            }
            if(!sample)continue;
            LONGLONG embedded=-1;
            TRY(sample->GetSampleTime(&embedded));
            if(frame==3 || pts!=2000000LL*frame || pts!=embedded){
                printf("FAIL expected_frame=%d time=%lld embedded=%lld\n",frame,pts,embedded);
                return 5;
            }
            ComPtr<IMFMediaBuffer> b;
            TRY(sample->ConvertToContiguousBuffer(&b));
            BYTE *bytes=nullptr;
            DWORD capacity=0,used=0;
            TRY(b->Lock(&bytes,&capacity,&used));
            bool ok=bytes && capacity>=used && used>=6144;
            for(int x=0;ok&&x<64;x++)ok=abs(bytes[x]-expected[frame])<=3;
            TRY(b->Unlock());
            if(!ok)return 6;
            ++samples;
            return 0;
        }
        return 12;
    };
    // Mid-stream flush, seek forward, rewind after EOS and seek into the middle.
    for(int first: {0,2,0,1}){
        if(samples){
            TRY(r->Flush(first==0?static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS):stream));
            PROPVARIANT pos={};
            pos.vt=VT_I8;
            pos.hVal.QuadPart=2000000LL*first;
            TRY(r->SetCurrentPosition(GUID_NULL,pos));
        }
        int end=samples?3:0;
        for(int frame=first;frame<=end;frame++){
            int rc=read(frame);
            if(rc)return rc;
        }
    }
    if(samples!=7 || ends!=3)return 13;
    printf("QA668 nv12=1 seek=3 flush=3 samples=%d eos=%d\n",samples,ends);
    HRESULT invalid=r->Flush(77);
    printf("QA668 invalid_stream_hr=%08lx\n",(unsigned long)invalid);

    return 0;
}

int main(){
    wchar_t dir[MAX_PATH],file[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir),written=0;
    if(!n||n>MAX_PATH-58)return 7;
    swprintf_s(file,MAX_PATH,L"%lsvg668-%lu-%llu.mp4",dir,GetCurrentProcessId(),GetTickCount64());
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
