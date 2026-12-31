// MSVC x64. Build with /DGENERATE_R32_GFX d3dcompiler.lib, redirect stdout
// to r32_shaders.h, then rebuild with /I<that directory> d3d11.lib.
// Use --fl110 to exercise replay on devices without native vertex stores.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#ifdef GENERATE_R32_GFX
#include <d3dcompiler.h>
int main() {
    const char shader[]=R"(
        RWByteAddressBuffer dst:register(u1);
        struct V { float4 pos:SV_Position; float4 tag:TEXCOORD0; };
        V vs(uint i:SV_VertexID,uint j:SV_InstanceID) {
            uint id=4*j+i;
            dst.Store(4*(2+id),id+1);
            V v;
            v.tag=float4(j==0?1:j==131071?2:j==131072?4:0,0,0,0);
            v.pos=v.tag.x>0?float4((i&1)?1:-1,(i&2)?1:-1,0,1):float4(-3,-3,0,1);
            return v;
        }
        void ps(V v) { dst.InterlockedOr(4,(uint)round(v.tag.x)); }
    )";
    for (int stage=0;stage<2;stage++) {
        const char *name=stage?"ps":"vs";
        ComPtr<ID3DBlob> blob,errors;
        if (FAILED(D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,name,
                              stage?"ps_5_0":"vs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&errors))) {
            if (errors) fprintf(stderr,"%s\n",(char*)errors->GetBufferPointer());
            return 1;
        }
        printf("static const unsigned char %s[]={\n",name);
        for (size_t i=0;i<blob->GetBufferSize();i++)
            printf("%u,%s",((BYTE*)blob->GetBufferPointer())[i],i%32==31?"\n":"");
        puts("};");
    }
    return 0;
}
#else
#include <d3d11.h>
#include <r32_shaders.h>
#define TRY(x) do { HRESULT h=(x); if(FAILED(h)){printf("FAIL line=%d hr=%08lx\n",__LINE__,h);return 2;} } while(0)
int main(int argc,char **argv) {
    if (argc>2 || (argc==2 && strcmp(argv[1],"--fl110"))) return 3;
    D3D_FEATURE_LEVEL request=argc==2?D3D_FEATURE_LEVEL_11_0:D3D_FEATURE_LEVEL_11_1, level={};
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&request,1,
                                 D3D11_SDK_VERSION,&d,&level,&c);
    if (FAILED(hr) || level!=request) {
        printf("R32_GFX request=%x selected=%x hr=%08lx blocked=1\n",request,level,hr);
        return 4;
    }
    ComPtr<ID3D11VertexShader> v;
    ComPtr<ID3D11PixelShader> p;
    hr=d->CreateVertexShader(vs,sizeof vs,nullptr,&v);
    if (request==D3D_FEATURE_LEVEL_11_0 && hr==E_INVALIDARG) {
        printf("R32_GFX level=%x CreateVertexShader hr=%08lx checks=0 blocked=1\n",level,hr);
        return 4;
    }
    TRY(hr);
    TRY(d->CreatePixelShader(ps,sizeof ps,nullptr,&p));
    c->VSSetShader(v.Get(),nullptr,0);
    c->PSSetShader(p.Get(),nullptr,0);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    D3D11_VIEWPORT vp={0,0,2,2,0,1};
    c->RSSetViewports(1,&vp);
    D3D11_RASTERIZER_DESC rd={};
    rd.FillMode=D3D11_FILL_SOLID;
    rd.CullMode=D3D11_CULL_NONE;
    rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;
    TRY(d->CreateRasterizerState(&rd,&rs));
    c->RSSetState(rs.Get());

    // Two float4 registers x four vertices x 131072 instances = 16 MiB.
    constexpr UINT rows=131073*4, bytes=(rows+3)*4;
    const UINT counts[]={131071,131072,131073,0,1};
    UINT records[_countof(counts)][4]={};
    for (UINT t=0;t<_countof(counts);t++) {
        records[t][0]=4;
        records[t][1]=counts[t];
    }
    D3D11_SUBRESOURCE_DATA init={records,0,0};
    ComPtr<ID3D11Buffer> out,read,args;
    D3D11_BUFFER_DESC bd={sizeof records,D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    TRY(d->CreateBuffer(&bd,&init,&args));
    bd={bytes,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&out));
    bd={bytes,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;
    ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=bytes/4;
    ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> uav;
    TRY(d->CreateUnorderedAccessView(out.Get(),&ud,&uav));
    UINT failures=0,checks=0,zero[4]={};
    for (UINT indirect=0;indirect<2;indirect++) for (UINT t=0;t<_countof(counts);t++) {
        const UINT n=counts[t];
        c->ClearUnorderedAccessViewUint(uav.Get(),zero);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,uav.GetAddressOf(),nullptr);
        if (indirect) c->DrawInstancedIndirect(args.Get(),16*t);
        else c->DrawInstanced(4,n,0,0);
        ID3D11UnorderedAccessView *none=nullptr;
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
        c->CopyResource(read.Get(),out.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        const UINT *word=(UINT*)m.pData;
        UINT bad=0;
        for (UINT i=0;i<rows;i++) bad+=word[2+i]!=(i<4*n?i+1:0);
        const UINT mask=(n?1u:0u)|(n>=131072?2u:0u)|(n>=131073?4u:0u);
        printf("R32_GFX indirect=%u instances=%u mismatch=%u mask=%u guards=%u,%u\n",
               indirect,n,bad,word[1],word[0],word[2+rows]);
        failures+=(bad!=0)+(word[1]!=mask)+(word[0]!=0)+(word[2+rows]!=0);
        checks+=4;
        c->Unmap(read.Get(),0);
    }
    printf("R32_GFX level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
#endif
