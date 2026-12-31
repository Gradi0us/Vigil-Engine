#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <cstdio>

static const GUID key={0xd382293a,0x07e4,0x4021,{0x83,0x50,0x4f,0x3b,0x10,0x1a,0x7c,0x5f}};
struct Probe final : IUnknown {
    LONG count=1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** p) override {
        if (!p) return E_POINTER;
        *p=nullptr;
        if (!IsEqualIID(iid,__uuidof(IUnknown))) return E_NOINTERFACE;
        *p=this; AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return InterlockedIncrement(&count);}
    ULONG STDMETHODCALLTYPE Release() override {return InterlockedDecrement(&count);}
};
template<class T> static bool check(T* d,int api) {
    Probe probe;
    bool pass=true;
    auto row=[&](const char* step,HRESULT hr,UINT n,bool ok){
        std::printf("QA637 dx=%d step=%s hr=%08lx n=%u refs=%ld ok=%d\n",api,step,(unsigned long)hr,n,probe.count,(int)ok);
        pass=pass&&ok;
    };
    UINT n=55,v=0x12345678,out=0;
    HRESULT hr=d->GetPrivateData(key,&n,nullptr);
    row("missing",hr,n,hr==DXGI_ERROR_NOT_FOUND);
    hr=d->SetPrivateData(key,sizeof(v),&v);
    row("store",hr,0,SUCCEEDED(hr));
    n=1;
    hr=d->GetPrivateData(key,&n,&out);
    row("small",hr,n,hr==DXGI_ERROR_MORE_DATA&&n==sizeof(v)&&!out);
    n=sizeof(out);
    hr=d->GetPrivateData(key,&n,&out);
    row("read",hr,n,SUCCEEDED(hr)&&out==v);
    hr=d->SetPrivateDataInterface(key,&probe);
    row("interface",hr,0,SUCCEEDED(hr)&&probe.count==2);
    n=0;
    hr=d->GetPrivateData(key,&n,nullptr);
    row("size",hr,n,SUCCEEDED(hr)&&n==sizeof(void*)&&probe.count==2);
    IUnknown* ptr=nullptr;
    n=sizeof(ptr);
    hr=d->GetPrivateData(key,&n,&ptr);
    row("acquire",hr,n,SUCCEEDED(hr)&&ptr==&probe&&probe.count==3);
    if(ptr)ptr->Release();
    hr=d->SetPrivateDataInterface(key,nullptr);
    row("null",hr,0,SUCCEEDED(hr)&&probe.count==1);
    n=sizeof(ptr); ptr=&probe;
    hr=d->GetPrivateData(key,&n,&ptr);
    row("after_null",hr,n,hr==S_OK&&n==sizeof(ptr)&&!ptr);
    hr=d->SetPrivateData(key,0,nullptr);
    row("clear",hr,0,SUCCEEDED(hr));
    hr=d->SetPrivateData(key,0,nullptr);
    row("repeat",hr,0,hr==S_FALSE);
    return pass;
}
int main(){
    ID3D11Device* d11=nullptr;
    ID3D12Device* d12=nullptr;
    D3D_FEATURE_LEVEL fl=D3D_FEATURE_LEVEL_11_0;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&fl,1,D3D11_SDK_VERSION,&d11,nullptr,nullptr);
    bool ok11=SUCCEEDED(hr)&&check(d11,11);
    if(!d11)std::printf("QA637 dx=11 create=%08lx\n",(unsigned long)hr);
    if(d11)d11->Release();
    hr=D3D12CreateDevice(nullptr,fl,IID_PPV_ARGS(&d12));
    bool ok12=SUCCEEDED(hr)&&check(d12,12);
    if(!d12)std::printf("QA637 dx=12 create=%08lx\n",(unsigned long)hr);
    if(d12)d12->Release();
    return !ok11||!ok12;
}
