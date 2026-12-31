// MSVC x64: cl /nologo /W4 /WX /MT /O2 /EHsc ref716.cpp d3d11.lib
// R31-G: clearing all pixel UAVs must preserve KEEP_RENDER_TARGETS, including
// targets above UAVStartSlot. Exercise both the low and high ends of the OM.
#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;
#define TRY(x) do { HRESULT hr=(x); if(FAILED(hr)){printf("FAIL716 line=%d hr=%08lx\n",__LINE__,hr);return 2;} } while(0)

int main() {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,
                          D3D11_SDK_VERSION,&dev,&level,&ctx));
    ComPtr<ID3D11Texture2D> tex[10];
    ComPtr<ID3D11RenderTargetView> targets[8];
    ComPtr<ID3D11UnorderedAccessView> views[2];
    ID3D11RenderTargetView *rt[8]={};
    ID3D11UnorderedAccessView *ua[2]={};
    D3D11_TEXTURE2D_DESC desc={4,4,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,
                                 D3D11_BIND_RENDER_TARGET|D3D11_BIND_UNORDERED_ACCESS,0,0};
    for(UINT i=0;i<10;i++) {
        TRY(dev->CreateTexture2D(&desc,nullptr,&tex[i]));
        if(i<8) {
            TRY(dev->CreateRenderTargetView(tex[i].Get(),nullptr,&targets[i]));
            rt[i]=targets[i].Get();
        } else {
            TRY(dev->CreateUnorderedAccessView(tex[i].Get(),nullptr,&views[i-8]));
            ua[i-8]=views[i-8].Get();
        }
    }
    UINT checks=0, failures=0;
    auto verify=[&](const char *test,UINT n,UINT start,UINT count) {
        ID3D11RenderTargetView *actual[8]={};
        ID3D11UnorderedAccessView *bound[64]={};
        ctx->OMGetRenderTargets(8,actual,nullptr);
        ctx->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,64,bound);
        for(UINT i=0;i<8;i++) {
            checks++;
            if(actual[i]!=(i<n?rt[i]:nullptr)) {
                failures++;
                printf("FAIL716 %s rtv=%u expectedCount=%u\n",test,i,n);
            }
            if(actual[i]) actual[i]->Release();
        }
        for(UINT i=0;i<64;i++) {
            checks++;
            if(bound[i]!=(i>=start && i<start+count?ua[i-start]:nullptr)) {
                failures++;
                printf("FAIL716 %s uav=%u expectedStart=%u expectedCount=%u\n",test,i,start,count);
            }
            if(bound[i]) bound[i]->Release();
        }
    };
    const UINT keep=D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL;
    const UINT targetsCount[]={1,3,8}, starts[]={0,1,2,7};
    for(UINT n:targetsCount) {
        for(UINT start:starts) {
            ctx->OMSetRenderTargetsAndUnorderedAccessViews(n,rt,nullptr,62,2,ua,nullptr);
            verify("initial",n,62,2);
            ctx->OMSetRenderTargetsAndUnorderedAccessViews(keep,nullptr,nullptr,start,0,nullptr,nullptr);
            verify("clear",n,0,0);
        }
    }
    ctx->OMSetRenderTargetsAndUnorderedAccessViews(keep,nullptr,nullptr,1,1,ua,nullptr);
    verify("nonempty",1,1,1);
    ctx->OMSetRenderTargetsAndUnorderedAccessViews(3,rt,nullptr,3,0,nullptr,nullptr);
    verify("replace",3,0,0);
    printf("QA716 level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
