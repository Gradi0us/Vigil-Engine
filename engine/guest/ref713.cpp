#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;
static unsigned checks, failures;
#define CHECK(x) do{++checks;if(!(x)){++failures;printf("FAIL713 line=%d\n",__LINE__);}}while(0)
static void mapped(ID3D11Device *d,ID3D11DeviceContext *ctx,UINT bind){
    D3D11_BUFFER_DESC desc={64,D3D11_USAGE_DYNAMIC,bind,D3D11_CPU_ACCESS_WRITE,0,0};
    ComPtr<ID3D11Buffer> b,r;
    CHECK(SUCCEEDED(d->CreateBuffer(&desc,nullptr,&b)));
    if(!b)return;
    desc={64,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    CHECK(SUCCEEDED(d->CreateBuffer(&desc,nullptr,&r)));
    if(!r)return;
    D3D11_MAPPED_SUBRESOURCE m={};
    for(UINT i=0;i<2;i++){
        HRESULT h=ctx->Map(b.Get(),0,i?D3D11_MAP_WRITE_NO_OVERWRITE:D3D11_MAP_WRITE_DISCARD,0,&m);
        CHECK(h==S_OK); if(FAILED(h))return;
        for(UINT j=0;j<8;j++)static_cast<UINT*>(m.pData)[i*8+j]=bind+i*8+j;
        ctx->Unmap(b.Get(),0);
    }
    ctx->CopyResource(r.Get(),b.Get());
    HRESULT h=ctx->Map(r.Get(),0,D3D11_MAP_READ,0,&m);
    CHECK(h==S_OK); if(FAILED(h))return;
    for(UINT j=0;j<16;j++) CHECK(static_cast<UINT*>(m.pData)[j]==bind+j);
    ctx->Unmap(r.Get(),0);
}
int main(){
    D3D_FEATURE_LEVEL req[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL rev[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_11_1};
    D3D_FEATURE_LEVEL bad[]={D3D_FEATURE_LEVEL_11_0,static_cast<D3D_FEATURE_LEVEL>(0xdead)};
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;
    HRESULT h=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,req,2,7,&d,&level,&c);
    CHECK(h==S_OK && d && c);if(!d||!c)return 2;
    CHECK(level==d->GetFeatureLevel() && (level==req[0]||level==req[1]));
    ComPtr<ID3D11Device1> d1;ComPtr<ID3D11DeviceContext1> c1;
    CHECK(d.As(&d1)==S_OK); CHECK(c.As(&c1)==S_OK);if(!d1||!c1)return 2;
    ComPtr<ID3D11Device> owner;c1->GetDevice(&owner);CHECK(owner.Get()==d.Get());
    D3D11_FEATURE_DATA_D3D11_OPTIONS opt={};
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opt,sizeof opt)==S_OK);
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opt,sizeof opt-4)==E_INVALIDARG);
    CHECK(opt.MapNoOverwriteOnDynamicConstantBuffer && opt.MapNoOverwriteOnDynamicBufferSRV);
    mapped(d.Get(),c.Get(),D3D11_BIND_CONSTANT_BUFFER);mapped(d.Get(),c.Get(),D3D11_BIND_SHADER_RESOURCE);
    D3D11_FEATURE_DATA_D3D11_OPTIONS1 opt1={};
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS1,&opt1,sizeof opt1)==S_OK);
    D3D11_FEATURE_DATA_DISPLAYABLE disp={};D3D11_FEATURE_DATA_D3D11_OPTIONS5 opt5={};
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_DISPLAYABLE,&disp,sizeof disp)==S_OK);
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS5,&opt5,sizeof opt5)==S_OK);
    CHECK(opt5.SharedResourceTier==disp.SharedResourceTier);
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_DISPLAYABLE,&disp,sizeof disp-4)==E_INVALIDARG);
    D3D11_FEATURE_DATA_FORMAT_SUPPORT fs={};
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT,&fs,sizeof fs)==S_OK && fs.OutFormatSupport==0x20001);
    UINT mask=0;CHECK(d->CheckFormatSupport(DXGI_FORMAT_UNKNOWN,&mask)==S_OK && mask==fs.OutFormatSupport);
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 fs2={};
    CHECK(d->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2,&fs2,sizeof fs2)==E_FAIL);
    void *out=nullptr;
    CHECK(d1->OpenSharedResource1(nullptr,__uuidof(ID3D11Texture2D),&out)==E_INVALIDARG && !out);
    CHECK(d1->OpenSharedResource(nullptr,__uuidof(ID3D11Texture2D),&out)==E_INVALIDARG && !out);
    struct Test{D3D_FEATURE_LEVEL *lv;UINT num,sdk;HRESULT hr;D3D_FEATURE_LEVEL got;};
    Test probes[]={{nullptr,0,7,S_OK,req[1]},{rev,2,7,S_OK,req[1]},{req+1,1,7,S_OK,req[1]},
        {bad,2,7,E_INVALIDARG,{}},{nullptr,1,7,E_INVALIDARG,{}},{req,0,7,DXGI_ERROR_UNSUPPORTED,{}},
        {req,1,0,E_INVALIDARG,{}},{req,1,7,level==req[0]?S_OK:DXGI_ERROR_UNSUPPORTED,level==req[0]?level:D3D_FEATURE_LEVEL{}}};
    unsigned id=0;
    for(auto t:probes){
        D3D_FEATURE_LEVEL got=req[0];ComPtr<ID3D11Device> x;
        h=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,t.lv,t.num,t.sdk,&x,&got,nullptr);
        printf("QA713 probe=%u hr=%08lx got=%x\n",id++,h,got);
        CHECK(h==t.hr); CHECK(got==t.got); CHECK(SUCCEEDED(h)?(x && x->GetFeatureLevel()==got):!x);
    }
    DXGI_SWAP_CHAIN_DESC invalid={};ComPtr<IDXGISwapChain> sc;ComPtr<ID3D11Device> other;
    D3D_FEATURE_LEVEL got=req[0];
    h=D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,req,2,7,&invalid,&sc,&other,&got,nullptr);
    CHECK(h==DXGI_ERROR_INVALID_CALL); CHECK(!got&&!sc&&!other);
    CHECK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,req,2,7,nullptr,&got,nullptr)==S_FALSE && got==level);
    printf("QA713 level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
