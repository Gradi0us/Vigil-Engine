#include <windows.h>
#include <d3d11_1.h>
#include <stdio.h>
#include <wrl/client.h>
#pragma comment(lib,"d3d11.lib")
using Microsoft::WRL::ComPtr;
#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d %s\n",__LINE__,#x); return 1; } } while (0)
#define HR(x) do { HRESULT hr_=(x); if (hr_!=S_OK) { printf("FAIL line=%d hr=%08lx %s\n",__LINE__,hr_,#x); return 2; } } while (0)

// Test capabilities on the selected device. A fallback pass never certifies FL11.1.
int main() {
    const D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level={};
    HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,
        D3D11_SDK_VERSION,&device,&level,&context));
    CHECK(level==levels[0] || level==levels[1]);
    ComPtr<ID3D11Device1> d;
    ComPtr<ID3D11DeviceContext1> c;
    HR(device.As(&d));
    HR(context.As(&c));
    D3D11_FEATURE_DATA_D3D11_OPTIONS opts={};
    HR(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opts,sizeof opts));
    printf("CASE level=%x logic=%d offsets=%d partial=%d\n",level,opts.OutputMergerLogicOp,
        opts.ConstantBufferOffsetting,opts.ConstantBufferPartialUpdate);
    if (level==levels[0]) CHECK(opts.OutputMergerLogicOp);
    if (opts.OutputMergerLogicOp) {
        D3D11_BLEND_DESC1 b={};
        auto &rt=b.RenderTarget[0];
        rt.SrcBlend=rt.SrcBlendAlpha=D3D11_BLEND_ONE;
        rt.DestBlend=rt.DestBlendAlpha=D3D11_BLEND_ZERO;
        rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        rt.LogicOpEnable=TRUE; rt.LogicOp=D3D11_LOGIC_OP_XOR;
        ComPtr<ID3D11BlendState1> state;
        HR(d->CreateBlendState1(&b,&state));
        D3D11_BLEND_DESC1 actual={};
        state->GetDesc1(&actual);
        CHECK(actual.RenderTarget[0].LogicOpEnable && actual.RenderTarget[0].LogicOp==D3D11_LOGIC_OP_XOR);
        puts("CASE blend_xor_descriptor=1");
    }
    if (opts.ConstantBufferOffsetting) {
        D3D11_BUFFER_DESC bd={}; bd.ByteWidth=1024; bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> input,output;
        HR(d->CreateBuffer(&bd,nullptr,&input));
        UINT start=16,count=32,outStart=0,outCount=0;
        c->VSSetConstantBuffers1(0,1,input.GetAddressOf(),&start,&count);
        c->VSGetConstantBuffers1(0,1,&output,&outStart,&outCount);
        CHECK(output.Get()==input.Get() && outStart==start && outCount==count);
        puts("CASE constant_offset=16 count=32");
    }
    D3D11_BUFFER_DESC bd={}; bd.ByteWidth=256; bd.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    ComPtr<ID3D11Buffer> buffer;
    HR(d->CreateBuffer(&bd,nullptr,&buffer));
    D3D11_UNORDERED_ACCESS_VIEW_DESC u={};
    u.Format=DXGI_FORMAT_R32_UINT; u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER; u.Buffer.NumElements=64;
    ComPtr<ID3D11UnorderedAccessView> view,back;
    HR(d->CreateUnorderedAccessView(buffer.Get(),&u,&view));
    const UINT slot=level==levels[0]?63:7;
    c->CSSetUnorderedAccessViews(slot,1,view.GetAddressOf(),nullptr);
    c->CSGetUnorderedAccessViews(slot,1,&back);
    CHECK(view.Get()==back.Get() && back);
    c->ClearState();
    back.Reset();
    c->CSGetUnorderedAccessViews(slot,1,&back);
    CHECK(!back);
    printf("PASS level=%x uav_slot=%u clear=1\n",level,slot);
}
