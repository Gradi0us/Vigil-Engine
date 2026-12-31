// cl /W4 /WX /O2 /MT /EHsc r32_opts.cpp d3d11.lib
#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <stdio.h>
#include <string.h>
using Microsoft::WRL::ComPtr;
#define TRY(call) do { HRESULT hr=(call); if(FAILED(hr)) { printf("FAIL line=%d hr=%08lx\n",__LINE__,hr); return 2; } } while(0)

int main(int argc, char **argv) {
    if (argc>2 || (argc==2 && strcmp(argv[1],"--warp"))) return 3;
    const D3D_FEATURE_LEVEL request=D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> imm;
    TRY(D3D11CreateDevice(nullptr,argc==2?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,
                          nullptr,0,&request,1,D3D11_SDK_VERSION,&dev,&level,&imm));
    D3D11_FEATURE_DATA_D3D11_OPTIONS opts={};
    TRY(dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opts,sizeof opts));
    if (level!=request || !opts.ClearView) {
        printf("R32_OPTS level=%x clear=%d blocked=1\n",level,opts.ClearView);
        return 4;
    }
    D3D11_TEXTURE3D_DESC desc={16,12,8,2,DXGI_FORMAT_R32_UINT,D3D11_USAGE_DEFAULT,
                              D3D11_BIND_UNORDERED_ACCESS,0,0};
    ComPtr<ID3D11Texture3D> tex,read;
    TRY(dev->CreateTexture3D(&desc,nullptr,&tex));
    desc.Usage=D3D11_USAGE_STAGING;
    desc.BindFlags=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(dev->CreateTexture3D(&desc,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.ViewDimension=D3D11_UAV_DIMENSION_TEXTURE3D;
    ud.Format=desc.Format;
    ComPtr<ID3D11UnorderedAccessView> middle,tail;
    ud.Texture3D={1,1,2};
    TRY(dev->CreateUnorderedAccessView(tex.Get(),&ud,&middle));
    ud.Texture3D={1,3,UINT(-1)};
    TRY(dev->CreateUnorderedAccessView(tex.Get(),&ud,&tail));
    tail->GetDesc(&ud);
    if (ud.Texture3D.FirstWSlice!=3 || ud.Texture3D.WSize!=1) {
        printf("FAIL tail first=%u size=%u\n",ud.Texture3D.FirstWSlice,ud.Texture3D.WSize);
        return 1;
    }
    const D3D11_TEX3D_UAV invalid[]={{1,1,0},{1,1,4},{1,4,1}};
    for (auto range:invalid) {
        ud.Texture3D=range;
        ComPtr<ID3D11UnorderedAccessView> bad;
        HRESULT status=dev->CreateUnorderedAccessView(tex.Get(),&ud,&bad);
        if (status!=E_INVALIDARG || bad) {
            printf("FAIL first=%u size=%u hr=%08lx\n",range.FirstWSlice,range.WSize,status);
            return 1;
        }
    }

    UINT checks=0,failures=0;
    for (UINT deferred=0;deferred<2;deferred++) {
        ComPtr<ID3D11DeviceContext> base;
        if (deferred) TRY(dev->CreateDeferredContext(0,&base));
        else base=imm;
        ComPtr<ID3D11DeviceContext1> ctx;
        TRY(base.As(&ctx));
        UINT seed[8][12][16];
        memset(seed,0x55,sizeof seed);
        for (UINT m=0;m<2;m++) imm->UpdateSubresource(tex.Get(),m,nullptr,seed,sizeof seed[0][0],sizeof seed[0]);
        const float a[4]={13},b[4]={27};
        const UINT c[4]={39};
        D3D11_RECT rect={2,1,5,4};
        ctx->ClearView(middle.Get(),a,nullptr,0);
        ctx->ClearView(middle.Get(),b,&rect,1);
        ctx->ClearUnorderedAccessViewUint(tail.Get(),c);
        if (deferred) {
            ComPtr<ID3D11CommandList> list;
            TRY(ctx->FinishCommandList(FALSE,&list));
            imm->ExecuteCommandList(list.Get(),FALSE);
        }
        imm->CopyResource(read.Get(),tex.Get());
        for (UINT m=0;m<2;m++) {
            D3D11_MAPPED_SUBRESOURCE map={};
            TRY(imm->Map(read.Get(),m,D3D11_MAP_READ,0,&map));
            for (UINT z=0;z<(desc.Depth>>m);z++) for (UINT y=0;y<(desc.Height>>m);y++) {
                const UINT *row=(const UINT*)((BYTE*)map.pData+z*map.DepthPitch+y*map.RowPitch);
                for (UINT x=0;x<(desc.Width>>m);x++) {
                    UINT expected=0x55555555;
                    if (m && z) expected=z==3?39:(x>=2 && x<5 && y>=1 && y<4)?27:13;
                    checks++;
                    if (row[x]!=expected && failures++<4)
                        printf("deferred=%u mip=%u xyz=%u,%u,%u expected=%u actual=%u\n",deferred,m,x,y,z,expected,row[x]);
                }
            }
            imm->Unmap(read.Get(),m);
        }
    }
    printf("R32_OPTS level=%x clear=%d checks=%u failures=%u\n",level,opts.ClearView,checks,failures);
    return failures?1:0;
}
