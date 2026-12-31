#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#define HR(call) do { HRESULT r=(call); if(FAILED(r)) { printf("FAIL line=%d hr=%08lx\n",__LINE__,r);return 1;} } while(0)
int main() {
    ComPtr<ID3D11Device> a,b;
    for (auto dev : {a.GetAddressOf(),b.GetAddressOf()}) {
        HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,dev,nullptr,nullptr));
    }
    D3D11_TEXTURE2D_DESC desc={};
    desc.Width=desc.Height=16;
    desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX|D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    ComPtr<ID3D11Texture2D> tex,other;
    ComPtr<IDXGIResource1> resource;
    ComPtr<ID3D11Device1> dev;
    HR(a->CreateTexture2D(&desc,nullptr,&tex));
    HR(tex.As(&resource));
    HR(b.As(&dev));
    HANDLE h=nullptr,copy=nullptr,me=GetCurrentProcess();
    HR(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ|DXGI_SHARED_RESOURCE_WRITE,nullptr,&h));
    if(!DuplicateHandle(me,h,me,&copy,0,FALSE,DUPLICATE_SAME_ACCESS)) return 2;
    if(!CloseHandle(h)) return 3;
    if(SUCCEEDED(dev->OpenSharedResource1(h,IID_PPV_ARGS(&other))) || other) return 4;
    HR(dev->OpenSharedResource1(copy,IID_PPV_ARGS(&other)));
    CloseHandle(copy);
    D3D11_TEXTURE2D_DESC got={};
    other->GetDesc(&got);
    if(got.Width!=16 || got.Height!=16 || got.Format!=desc.Format) return 5;
    puts("PASS closed handle rejected, duplicate opened on second D3D11 device");
    return 0;
}
