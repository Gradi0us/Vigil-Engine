#include <windows.h>
#include <d3d11_1.h>
#include <stdio.h>
#include <wrl/client.h>
#pragma comment(lib,"d3d11.lib")
using Microsoft::WRL::ComPtr;
int main() {
    const D3D_FEATURE_LEVEL list[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL best={};
    for (UINT i=0;i<3;i++) {
        ComPtr<ID3D11Device> d;
        D3D_FEATURE_LEVEL chosen={};
        HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,
            i==2?nullptr:list,i==2?0:i+1,D3D11_SDK_VERSION,&d,&chosen,nullptr);
        printf("CASE request%u hr=%08lx level=%x\n",i,hr,chosen);
        if(i==0 && hr==DXGI_ERROR_UNSUPPORTED && !d)continue;
        if(FAILED(hr)||!d||d->GetFeatureLevel()!=chosen)return 1;
        if(i==0)best=chosen;
        if (chosen!=(i!=2 && best ? D3D_FEATURE_LEVEL_11_1 : D3D_FEATURE_LEVEL_11_0))return 2;
        D3D11_FEATURE_DATA_D3D11_OPTIONS opts={};
        if(FAILED(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opts,sizeof opts)))return 3;
        printf("CASE options%u logic=%d offsets=%d partial=%d\n",i,opts.OutputMergerLogicOp,opts.ConstantBufferOffsetting,opts.ConstantBufferPartialUpdate);
        if(chosen==D3D_FEATURE_LEVEL_11_1 && !opts.OutputMergerLogicOp)return 4;
    }
    puts("PASS ordered_and_default_levels");
}
