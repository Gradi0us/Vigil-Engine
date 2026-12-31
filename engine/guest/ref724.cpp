// D3D11.1 OM shares its 64 registers between render targets and UAVs.
// With no RTV we check all 64 VS stores and depth. With RTV0 we can
// legally bind u1..u63 and check the VS varying via color readback.
// Request exactly 11_1 unless --fl110 explicitly selects the control.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE724
#include <d3dcompiler.h>
#include <string>
static bool emit(const char *name, const char *profile, const std::string &source) {
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main",
                          profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors))) {
        if (errors) fprintf(stderr, "%s\n", (const char *)errors->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n", name);
    for (size_t k=0; k<code->GetBufferSize(); k++)
        printf("%u,%s", ((const BYTE *)code->GetBufferPointer())[k], k%32==31?"\n":"");
    puts("};");
    return true;
}
static bool vertex(unsigned first) {
    std::string declarations, stores;
    for (unsigned slot=first; slot<64; slot++) {
        std::string n=std::to_string(slot);
        declarations+="RWByteAddressBuffer b"+n+":register(u"+n+");\n";
        stores+="b"+n+".Store(i*4, seed + "+n+"*256 + i);\n";
    }
    return emit(first ? "vs63" : "vs64", "vs_5_0", declarations + R"(
        void main(uint i:SV_VertexID, out float4 p:SV_Position,
                  out nointerpolation uint tag:TEXCOORD0) {
            p=float4(i==2?3:-1,i==1?3:-1,0.25,1);
            uint seed=b63.Load(12);
            tag=seed;
        )" + stores + "}");
}
int main() {
    return !(vertex(0) && vertex(1) && emit("ps724","ps_5_0",R"(
        uint main(float4 p:SV_Position, nointerpolation uint tag:TEXCOORD0):SV_Target {
            return tag + (uint)p.x + 4*(uint)p.y;
        })"));
}
#else
#include <d3d11_1.h>
#include <shader724.h>
#define TRY(x) do { HRESULT hr_=(x); if (FAILED(hr_)) { printf("FAIL724 line=%d hr=%08lx\n",__LINE__,hr_); return 2; } } while(0)
static UINT checks, failures;
static void check(UINT actual, UINT expected, UINT pass, const char *what, UINT index) {
    checks++;
    if (actual!=expected && ++failures<=16)
        printf("FAIL724 pass=%u %s[%u] got=%08x expected=%08x\n", pass, what, index, actual, expected);
}
int main(int argc, char **argv) {
    if (argc>2 || (argc==2 && strcmp(argv[1],"--fl110"))) return 3;
    const D3D_FEATURE_LEVEL requested=argc==2 ? D3D_FEATURE_LEVEL_11_0 : D3D_FEATURE_LEVEL_11_1;
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    printf("QA724 requested=%x\n",requested);
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&requested,1,
                          D3D11_SDK_VERSION,&dev,&level,&ctx));
    check(level,requested,0,"returned",0);
    check(dev->GetFeatureLevel(),requested,0,"device",0);
    ComPtr<ID3D11VertexShader> vs[2];
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(vs64,sizeof vs64,nullptr,&vs[0]));
    TRY(dev->CreateVertexShader(vs63,sizeof vs63,nullptr,&vs[1]));
    TRY(dev->CreatePixelShader(ps724,sizeof ps724,nullptr,&ps));

    ComPtr<ID3D11Buffer> buffers[64], staging;
    ComPtr<ID3D11UnorderedAccessView> uavs[64];
    D3D11_BUFFER_DESC bd={16,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,
                          D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;
    ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=4;
    ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    for (UINT k=0;k<64;k++) {
        TRY(dev->CreateBuffer(&bd,nullptr,&buffers[k]));
        TRY(dev->CreateUnorderedAccessView(buffers[k].Get(),&ud,&uavs[k]));
    }
    bd={64*16,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&staging));
    ComPtr<ID3D11Texture2D> image[2], read[2];
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11RenderTargetView> color;
    for (UINT r=0;r<2;r++) {
        D3D11_TEXTURE2D_DESC td={4,4,1,1,r?DXGI_FORMAT_R32_UINT:DXGI_FORMAT_D32_FLOAT,
            {1,0},D3D11_USAGE_DEFAULT,UINT(r?D3D11_BIND_RENDER_TARGET:D3D11_BIND_DEPTH_STENCIL),0,0};
        TRY(dev->CreateTexture2D(&td,nullptr,&image[r]));
        td.Usage=D3D11_USAGE_STAGING;
        td.BindFlags=0;
        td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        TRY(dev->CreateTexture2D(&td,nullptr,&read[r]));
    }
    TRY(dev->CreateDepthStencilView(image[0].Get(),nullptr,&depth));
    TRY(dev->CreateRenderTargetView(image[1].Get(),nullptr,&color));
    D3D11_VIEWPORT vp={0,0,4,4,0,1};
    ctx->RSSetViewports(1,&vp);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    for (UINT pass=0;pass<4;pass++) {
        const UINT first=pass%2;
        const UINT flip=pass>=2 ? 63u : 0u;
        UINT data[64][4];
        ID3D11UnorderedAccessView *bound[64]={}, *actual[64]={};
        for (UINT k=0;k<64;k++) {
            for (UINT i=0;i<3;i++) data[k][i]=0xdead0000u+4*k+i;
            data[k][3]=0x12300000u+pass*0x10000u+k;
            ctx->UpdateSubresource(buffers[k].Get(),0,nullptr,data[k],0,0);
            bound[k]=uavs[k^flip].Get();
        }
        const UINT seed=data[63^flip][3];
        ctx->VSSetShader(vs[first].Get(),nullptr,0);
        ctx->PSSetShader(first?ps.Get():nullptr,nullptr,0);
        const float clear[4]={};
        if (first) ctx->ClearRenderTargetView(color.Get(),clear);
        else ctx->ClearDepthStencilView(depth.Get(),D3D11_CLEAR_DEPTH,1.0f,0);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(first,first?color.GetAddressOf():nullptr,
            first?nullptr:depth.Get(),first,64-first,bound+first,nullptr);
        ctx->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,64,actual);
        for (UINT k=0;k<64;k++) {
            check(actual[k]==(k<first?nullptr:bound[k]),1,pass,"binding",k);
            if (actual[k]) actual[k]->Release();
        }
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        for (UINT k=0;k<64;k++) {
            ctx->CopySubresourceRegion(staging.Get(),0,16*k,0,0,buffers[k].Get(),0,nullptr);
            const UINT slot=k^flip;
            if (slot>=first) for (UINT i=0;i<3;i++) data[k][i]=seed+256*slot+i;
        }
        ctx->CopyResource(read[first].Get(),image[first].Get());
        D3D11_MAPPED_SUBRESOURCE mapped={};
        TRY(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        const UINT *values=(const UINT *)mapped.pData;
        for (UINT k=0;k<64;k++) for (UINT i=0;i<4;i++)
            check(values[k*4+i],data[k][i],pass,"word",4*k+i);
        ctx->Unmap(staging.Get(),0);
        TRY(ctx->Map(read[first].Get(),0,D3D11_MAP_READ,0,&mapped));
        for (UINT y=0;y<4;y++) for (UINT x=0;x<4;x++) {
            UINT v;
            memcpy(&v,(const BYTE *)mapped.pData+y*mapped.RowPitch+4*x,4);
            check(v,first?seed+4*y+x:0x3e800000u,pass,first?"color":"depth",4*y+x);
        }
        ctx->Unmap(read[first].Get(),0);
        printf("QA724 pass=%u slots=%u reversed=%u raster=%s failed=%u\n",
               pass,64-first,flip!=0,first?"color":"depth",failures);
    }
    TRY(dev->GetDeviceRemovedReason());
    printf("QA724 level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
#endif
