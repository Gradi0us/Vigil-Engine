#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <stdio.h>
#pragma comment(lib,"d3d11.lib")
using Microsoft::WRL::ComPtr;
static HRESULT test(ID3D11Device *dev,ID3D11DeviceContext *ctx,ID3D11Device1 *other, unsigned i) {
    D3D11_TEXTURE2D_DESC d={};
    unsigned widths[]={1,2,3,7,16,31,32,63,127,256};
    d.Width=widths[i%10]; d.Height=1+7*(i/10);
    d.Format=i%2?DXGI_FORMAT_B8G8R8A8_UNORM:DXGI_FORMAT_R8G8B8A8_UNORM;
    d.ArraySize=d.SampleDesc.Count=d.MipLevels=1;
    d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    if(other) d.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX|D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    ComPtr<ID3D11Texture2D> a,b;
#define CHECK(x) do{HRESULT h_=(x);if(h_!=S_OK)return h_;}while(0)
    CHECK(dev->CreateTexture2D(&d,nullptr,&a));
    ComPtr<IDXGIKeyedMutex> m,n;
    ComPtr<ID3D11DeviceContext> consumer;
    if(other){
        ComPtr<IDXGIResource1> res; CHECK(a.As(&res));
        HANDLE h=nullptr;
        CHECK(res->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ|DXGI_SHARED_RESOURCE_WRITE,nullptr,&h));
        HRESULT hr=other->OpenSharedResource1(h,IID_PPV_ARGS(&b)); CloseHandle(h); CHECK(hr);
        CHECK(a.As(&m)); CHECK(b.As(&n)); CHECK(m->AcquireSync(0,1000));
    } else b=a;
    DWORD data[256*80];
    for(unsigned j=0;j<d.Width*d.Height;j++) data[j]=0xff000000|(i<<16)|j;
    ctx->UpdateSubresource(a.Get(),0,nullptr,data,4*d.Width,0);ctx->Flush();
    if(other){
        CHECK(m->ReleaseSync(1)); CHECK(n->AcquireSync(1,1000));
        dev=other; other->GetImmediateContext(&consumer); ctx=consumer.Get();
    }
    d.MiscFlags=d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ; d.Usage=D3D11_USAGE_STAGING;
    ComPtr<ID3D11Texture2D> staging;
    CHECK(dev->CreateTexture2D(&d,nullptr,&staging));
    ctx->CopyResource(staging.Get(),b.Get());
    D3D11_MAPPED_SUBRESOURCE map={};
    CHECK(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
    bool ok=true;
    for(unsigned y=0;y<d.Height;y++) if(memcmp((BYTE*)map.pData+y*map.RowPitch,data+y*d.Width,4*d.Width))ok=false;
    ctx->Unmap(staging.Get(),0);
    if(other) CHECK(n->ReleaseSync(0));
    return ok?S_OK:E_FAIL;
}
int main(){
    ComPtr<ID3D11Device> dev,b;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Device1> other;
    for(unsigned i=0;i<2;i++){
        HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,7,
                i?b.GetAddressOf():dev.GetAddressOf(),nullptr,i?nullptr:ctx.GetAddressOf());
        if(FAILED(hr)) return 2;
    }
    if(FAILED(b.As(&other)))return 3;
    for(unsigned i=0;i<145;i++)printf("CASE gpu.%s%u %08lx\n",i<100?"texture":"shared",i,test(dev.Get(),ctx.Get(),i<100?nullptr:other.Get(),i%100));
    return 0;
}
