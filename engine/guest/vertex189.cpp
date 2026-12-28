// From x64 Native Tools, generate headers for cs and vs using
// fxc /T cs_5_0 /E cs /Vn cs189 /Fh %TEMP%\cs189.h vertex189.hlsl
// fxc /T vs_5_0 /E vs /Vn vs189 /Fh %TEMP%\vs189.h vertex189.hlsl
// cl /O2 /MT /I"%TEMP%" vertex189.cpp
#include <windows.h>
#include <d3d11_1.h>
#include <stdio.h>
#include <wrl/client.h>
#include "cs189.h"
#include "vs189.h"
#pragma comment(lib,"d3d11.lib")
using Microsoft::WRL::ComPtr;
#define HR(call) do {HRESULT h=(call); if(FAILED(h)){printf("FAIL line=%d hr=%08lx\n",__LINE__,h); return 1;}}while(0)
enum { Words=259 };
static int check(bool vertex, UINT *reference) {
    D3D_FEATURE_LEVEL level=vertex?D3D_FEATURE_LEVEL_11_1:D3D_FEATURE_LEVEL_11_0,got={};
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    HRESULT result=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,D3D11_SDK_VERSION,&d,&got,&c);
    if(vertex && result==DXGI_ERROR_UNSUPPORTED) {
        puts("SKIP vertex FL11.1 unavailable");
        return 0;
    }
    HR(result);
    if(got!=level || !d || !c)return 2;
    D3D11_BUFFER_DESC b={Words*4,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS};
    UINT zeros[Words]={};
    D3D11_SUBRESOURCE_DATA init={zeros};
    ComPtr<ID3D11Buffer> output,readback;
    HR(d->CreateBuffer(&b,&init,&output));
    b.Usage=D3D11_USAGE_STAGING;
    b.BindFlags=0;
    b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    HR(d->CreateBuffer(&b,nullptr,&readback));
    D3D11_UNORDERED_ACCESS_VIEW_DESC u={DXGI_FORMAT_R32_UINT,D3D11_UAV_DIMENSION_BUFFER};
    u.Buffer.NumElements=Words;
    ComPtr<ID3D11UnorderedAccessView> view;
    HR(d->CreateUnorderedAccessView(output.Get(),&u,&view));
    if(vertex) {
        ComPtr<ID3D11VertexShader> vs;
        HR(d->CreateVertexShader(vs189,sizeof vs189,nullptr,&vs));
        c->VSSetShader(vs.Get(),nullptr,0);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,1,view.GetAddressOf(),nullptr);
        D3D11_VIEWPORT vp={0,0,32,32,0,1};
        c->RSSetViewports(1,&vp);
        c->Draw(251,0);
    } else {
        ComPtr<ID3D11ComputeShader> cs;
        HR(d->CreateComputeShader(cs189,sizeof cs189,nullptr,&cs));
        c->CSSetShader(cs.Get(),nullptr,0);
        c->CSSetUnorderedAccessViews(0,1,view.GetAddressOf(),nullptr);
        c->Dispatch(4,1,1);
    }
    c->ClearState();
    c->CopyResource(readback.Get(),output.Get());
    D3D11_MAPPED_SUBRESOURCE data={};
    HR(c->Map(readback.Get(),0,D3D11_MAP_READ,0,&data));
    UINT *values=(UINT*)data.pData;
    int failure=0;
    for(UINT i=0;i<Words;i++){
        UINT expected=i<251? ((i*997u+17u)^0x51234567u): (i==258?0x07ffffffu:0xffffffffu);
        if(values[i]!=expected || (vertex && values[i]!=reference[i])){
            printf("FAIL stage=%s i=%u actual=%08x expected=%08x\n",vertex?"vs":"cs",i,values[i],expected);
            failure=3;
            break;
        }
        if(!vertex)reference[i]=values[i];
    }
    c->Unmap(readback.Get(),0);
    if(!failure)printf("PASS stage=%s writes=251 atomic_masks=8\n",vertex?"vs":"cs");
    return failure;
}
int main(){
    UINT reference[Words]={};
    int r=check(false,reference);
    return r?r:check(true,reference);
}
