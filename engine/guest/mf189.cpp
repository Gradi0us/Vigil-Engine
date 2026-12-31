#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <stdio.h>
#pragma comment(lib,"mfplat.lib")
#pragma comment(lib,"mfuuid.lib")
#pragma comment(lib,"ole32.lib")
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))||FAILED(MFStartup(MF_VERSION)))return 1;
    MFT_REGISTER_TYPE_INFO in={MFMediaType_Video,MFVideoFormat_H264};
    const UINT32 flags[]={0,1,2,4,16,64,128,20,17,0x3f};
    for(UINT32 f: flags){
        IMFActivate **list=nullptr;
        UINT32 n=0;
        HRESULT hr=MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER,f,&in,nullptr,&list,&n);
        printf("CASE mf.%u hr=%08lx n=%u\n",f,hr,n);
        for(UINT32 j=0;j<n;j++) list[j]->Release();
        CoTaskMemFree(list);
    }
    MFShutdown(); CoUninitialize();
}
