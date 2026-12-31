// cl /O2 /MT /EHsc gpu188.cpp d3d11.lib dxgi.lib
// Compare with gpu183: the hot loop measures handle lifetime on two devices
// within one process, not the cost of transferring pixels across processes.
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d win32=%lu\n",__LINE__,GetLastError()); return 1; } } while(0)
#define HR(x) do { HRESULT hr_=(x); if(hr_!=S_OK) { printf("FAIL line=%d hr=%08lx\n",__LINE__,hr_); return 2; } } while(0)

int main() {
    ComPtr<ID3D11Device> a,b;
    HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&a,nullptr,nullptr));
    HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&b,nullptr,nullptr));
    ComPtr<ID3D11Device1> dev;
    HR(b.As(&dev));
    D3D11_TEXTURE2D_DESC d={};
    d.Width=37; d.Height=19;
    d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    d.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX|D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    ComPtr<ID3D11Texture2D> tex,other;
    HR(a->CreateTexture2D(&d,nullptr,&tex));
    ComPtr<IDXGIResource1> resource;
    HR(tex.As(&resource));
    HANDLE h=nullptr,copy=nullptr,me=GetCurrentProcess();
    HR(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ|DXGI_SHARED_RESOURCE_WRITE,nullptr,&h));
    // A zero-access duplicate must not silently gain write privileges.
    if (DuplicateHandle(me,h,me,&copy,0,FALSE,0)) {
        HRESULT denied=dev->OpenSharedResource1(copy,IID_PPV_ARGS(&other));
        CHECK(CloseHandle(copy));
        printf("CASE zero_access_open=%08lx\n",denied);
        CHECK(FAILED(denied) && !other);
    } else printf("CASE zero_access_duplicate_denied=%lu\n",GetLastError());
    DWORD before=0,after=0;
    for (unsigned i=0;i<=10000;++i) {
        CHECK(DuplicateHandle(me,h,me,&copy,0,FALSE,DUPLICATE_SAME_ACCESS));
        HR(dev->OpenSharedResource1(copy,IID_PPV_ARGS(&other)));
        CHECK(CloseHandle(copy));
        D3D11_TEXTURE2D_DESC got={};
        other->GetDesc(&got);
        CHECK(got.Width==d.Width && got.Height==d.Height && got.Format==d.Format);
        other.Reset();
        if (!i) GetProcessHandleCount(me,&before); // warm up runtime handles
    }
    GetProcessHandleCount(me,&after);
    printf("CASE handles_before=%lu handles_after=%lu\n",before,after);
    CHECK(!before || !after || after<=before+4);
    CHECK(DuplicateHandle(me,h,me,&copy,0,FALSE,DUPLICATE_SAME_ACCESS));
    CHECK(CloseHandle(h));
    CHECK(FAILED(dev->OpenSharedResource1(h,IID_PPV_ARGS(&other))) && !other);
    resource.Reset(); tex.Reset();
    HR(dev->OpenSharedResource1(copy,IID_PPV_ARGS(&other)));
    CHECK(CloseHandle(copy));
    ComPtr<IDXGIKeyedMutex> key;
    HR(other.As(&key));
    HR(key->AcquireSync(0,2000));
    HR(key->ReleaseSync(1));
    puts("PASS devices=2 BGRA8 duplicates=10000 closed_rejected=1 source_released=1");
    return 0;
}
