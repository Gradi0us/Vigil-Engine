#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <cstdio>

int main(){
    const struct {const wchar_t *dll; const char *symbol;} checks[]={
        {L"vcruntime140.dll","__CxxFrameHandler3"},
        {L"vcruntime140_1.dll","__CxxFrameHandler4"},
        {L"msvcp140.dll","_Mtx_lock"},
        {L"ucrtbase.dll","malloc"},
        {L"api-ms-win-crt-runtime-l1-1-0.dll","_initterm"},
        {L"mfplat.dll","MFStartup"},
        {L"mfreadwrite.dll","MFCreateSourceReaderFromURL"},
        {L"msmpeg2vdec.dll","DllGetClassObject"},
        {L"msvproc.dll","DllGetClassObject"},
        {L"dxgi.dll","CreateDXGIFactory1"},
        {L"d3d11.dll","D3D11CreateDevice"},
        {L"d3d12.dll","D3D12CreateDevice"}
    };
    for(const auto& x:checks) {
        HMODULE m=LoadLibraryExW(x.dll,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        bool ok=m&&GetProcAddress(m,x.symbol);
        DWORD err=ok?0:GetLastError();
        std::printf("LIB %ls %s loaded=%d export=%d error=%lu\n",x.dll,x.symbol,m!=nullptr,ok,err);
        if(m)FreeLibrary(m);
    }
    bool pass=true;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_11_1};
    for(auto requested:levels){
        ID3D11Device* d=nullptr;
        D3D_FEATURE_LEVEL got{};
        HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&requested,1,D3D11_SDK_VERSION,&d,&got,nullptr);
        bool valid=SUCCEEDED(hr)&&d&&got==requested;
        std::printf("D11 req=%x hr=%08lx actual=%x valid=%d\n",requested,(unsigned long)hr,got,valid);
        if(requested==D3D_FEATURE_LEVEL_11_0||SUCCEEDED(hr))pass &= valid;
        if(d)d->Release();
    }
    ID3D12Device5* d=nullptr;
    HRESULT hr=D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&d));
    std::printf("D12 req=c000 hr=%08lx device5=%d\n",(unsigned long)hr,d!=nullptr);
    if(!d)return 2;
    D3D12_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER id={};
    auto status=d->CheckDriverMatchingIdentifier(D3D12_SERIALIZED_DATA_RAYTRACING_ACCELERATION_STRUCTURE,&id);
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 caps={};
    hr=d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&caps,sizeof caps);
    std::printf("D12 OPTIONS5=%08lx dxr=%d zeroIdStatus=%d\n",(unsigned long)hr,caps.RaytracingTier,status);
    pass &= status!=D3D12_DRIVER_MATCHING_IDENTIFIER_COMPATIBLE_WITH_DEVICE;
    if(SUCCEEDED(hr)&&caps.RaytracingTier==D3D12_RAYTRACING_TIER_NOT_SUPPORTED)
        pass &= status==D3D12_DRIVER_MATCHING_IDENTIFIER_UNSUPPORTED_TYPE;
    d->Release();
    std::printf("QA653 baseline=%d\n",pass);
    return pass?0:3;
}
