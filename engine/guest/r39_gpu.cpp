// Strict D3D11.1 test. Build with tools/build_r39_gpu.cmd on the Windows host.
// No arguments: VS UAVs at u1 and u63 plus a real render target.
// --all: 64 VS UAVs in one draw, no render target. --warp: host reference.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#ifdef R39_DXBC
#include <d3dcompiler.h>
#include <string>
static bool compile(const char *name, const std::string &src, const char *profile) {
    ComPtr<ID3DBlob> blob, err;
    HRESULT hr=D3DCompile(src.data(),src.size(),nullptr,nullptr,nullptr,"main",profile,
                          D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_WARNINGS_ARE_ERRORS,0,&blob,&err);
    if (FAILED(hr)) {
        fprintf(stderr,"%s hr=%08lx %s\n",name,hr,err ? static_cast<const char *>(err->GetBufferPointer()) : "");
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    const BYTE *data=static_cast<const BYTE *>(blob->GetBufferPointer());
    for (size_t i=0; i<blob->GetBufferSize(); ++i) printf("%u,%s",data[i],i%32==31 ? "\n":"");
    puts("};");
    return true;
}
static std::string vertex(bool all) {
    std::string defs, body;
    for (unsigned slot=0;slot<64;++slot) {
        if (!all && slot!=1 && slot!=63) continue;
        auto n=std::to_string(slot);
        defs+="RWByteAddressBuffer data"+n+" : register(u"+n+");\n";
        body+="data"+n+".InterlockedAdd((i+1)*4,"+n+"u*16u+i+1u);\n";
    }
    return defs+R"(
    float4 main(uint v:SV_VertexID,uint inst:SV_InstanceID):SV_Position {
        uint i=v+inst*3;
    )"+body+R"(
        float2 corner=float2((v<<1)&2,v&2);
        return float4(corner*float2(2,-2)+float2(-1,1),0.5,1);
    })";
}
int main() {
    if (!compile("sparseVS",vertex(false),"vs_5_0") || !compile("allVS",vertex(true),"vs_5_0") ||
        !compile("colorPS","float4 main():SV_Target {return float4(0,1,0,1);}","ps_5_0")) return 1;
    return fflush(stdout) || ferror(stdout);
}
#else
#include <d3d11.h>
#include <r39_gpu_shaders.h>

#define TRY(call) do { HRESULT result=(call); if (FAILED(result)) { \
    printf("FAIL line=%d hr=%08lx call=%s\n",__LINE__,result,#call); return 2; } } while(0)

int main(int argc,char **argv) {
    bool all=false, warp=false;
    for (int j=1;j<argc;++j) {
        if (!strcmp(argv[j],"--all") && !all) all=true;
        else if (!strcmp(argv[j],"--warp") && !warp) warp=true;
        else return 3;
    }
    constexpr D3D_FEATURE_LEVEL request=D3D_FEATURE_LEVEL_11_1;
    D3D_FEATURE_LEVEL selected={};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    HRESULT hr=D3D11CreateDevice(nullptr,warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
                                 nullptr,0,&request,1,D3D11_SDK_VERSION,&dev,&selected,&ctx);
    printf("R39_GPU driver=%s request=%04x selected=%04x uavs=%u hr=%08lx\n",
           warp ? "warp":"hardware",request,selected,all ? 64u : 2u,hr);
    if (hr==DXGI_ERROR_UNSUPPORTED || hr==E_INVALIDARG) return 4;
    TRY(hr);
    if (!dev || !ctx || selected!=request || dev->GetFeatureLevel()!=request) {
        puts("FAIL wrong feature level or missing device");
        return 1;
    }
    ComPtr<ID3D11VertexShader> vs;
    TRY(dev->CreateVertexShader(all ? allVS : sparseVS,all ? sizeof(allVS):sizeof(sparseVS),nullptr,&vs));
    constexpr UINT width=19, height=13;
    ComPtr<ID3D11Texture2D> target, staging;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11PixelShader> ps;
    if (!all) {
        TRY(dev->CreatePixelShader(colorPS,sizeof(colorPS),nullptr,&ps));
        D3D11_TEXTURE2D_DESC tex={width,height,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},
                                  D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
        TRY(dev->CreateTexture2D(&tex,nullptr,&target));
        TRY(dev->CreateRenderTargetView(target.Get(),nullptr,&rtv));
        tex.BindFlags=0; tex.Usage=D3D11_USAGE_STAGING; tex.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        TRY(dev->CreateTexture2D(&tex,nullptr,&staging));
        const FLOAT clear[]={1,0,1,1};
        ctx->ClearRenderTargetView(rtv.Get(),clear);
    }
    // Both guards and data have a slot-specific seed. Rendering without
    // replay, repeating replay, or confusing the u1/u63 bindings must fail.
    constexpr UINT words=8;
    ComPtr<ID3D11Buffer> gpu[64], read[64];
    ComPtr<ID3D11UnorderedAccessView> uav[64];
    ID3D11UnorderedAccessView *bindings[64]={};
    for (UINT s=0;s<64;++s) {
        if (!all && s!=1 && s!=63) continue;
        UINT seed[words];
        for (UINT &x : seed) x=0x39000000u+(s<<16);
        const D3D11_SUBRESOURCE_DATA init={seed,0,0};
        D3D11_BUFFER_DESC desc={sizeof(seed),D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,
                                0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
        TRY(dev->CreateBuffer(&desc,&init,&gpu[s]));
        desc={sizeof(seed),D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
        TRY(dev->CreateBuffer(&desc,nullptr,&read[s]));
        D3D11_UNORDERED_ACCESS_VIEW_DESC view={};
        view.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        view.Format=DXGI_FORMAT_R32_TYPELESS;
        view.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
        view.Buffer.NumElements=words;
        TRY(dev->CreateUnorderedAccessView(gpu[s].Get(),&view,&uav[s]));
        bindings[s]=uav[s].Get();
    }
    const UINT first=all ? 0u:1u;
    ctx->OMSetRenderTargetsAndUnorderedAccessViews(first,all ? nullptr : rtv.GetAddressOf(),
                                                    nullptr,first,64-first,bindings+first,nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->PSSetShader(ps.Get(),nullptr,0);
    const D3D11_VIEWPORT vp={0,0,width,height,0,1};
    ctx->RSSetViewports(1,&vp);
    ctx->DrawInstanced(3,2,0,0);
    ID3D11UnorderedAccessView *empty[64]={};
    ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,64,empty,nullptr);
    for (UINT s=0;s<64;++s) if (bindings[s]) ctx->CopyResource(read[s].Get(),gpu[s].Get());
    if (!all) ctx->CopyResource(staging.Get(),target.Get());
    UINT checked=0,pixels=0,bad=0;
    for (UINT s=0;s<64;++s) {
        if (!bindings[s]) continue;
        D3D11_MAPPED_SUBRESOURCE map={};
        TRY(ctx->Map(read[s].Get(),0,D3D11_MAP_READ,0,&map));
        if (!map.pData) { ctx->Unmap(read[s].Get(),0); puts("FAIL missing UAV data"); return 2; }
        auto data=static_cast<const UINT *>(map.pData);
        for (UINT j=0;j<words;++j) {
            UINT want=0x39000000u+(s<<16);
            if (j>0 && j+1<words) want+=16*s+j;
            if (data[j]!=want && bad++<8)
                printf("FAIL slot=%u word=%u expected=%08x actual=%08x\n",s,j,want,data[j]);
            ++checked;
        }
        ctx->Unmap(read[s].Get(),0);
    }
    if (!all) {
        D3D11_MAPPED_SUBRESOURCE map={};
        TRY(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
        if (!map.pData || map.RowPitch<4*width) {
            ctx->Unmap(staging.Get(),0); puts("FAIL invalid image"); return 2;
        }
        for (UINT y=0;y<height;++y) {
            auto row=reinterpret_cast<const UINT *>(static_cast<const BYTE *>(map.pData)+size_t(y)*map.RowPitch);
            for (UINT x=0;x<width;++x) {
                if (row[x]!=0xff00ff00u && bad++<8)
                    printf("FAIL xy=%u,%u expected=ff00ff00 actual=%08x\n",x,y,row[x]);
                ++pixels;
            }
        }
        ctx->Unmap(staging.Get(),0);
    }
    TRY(dev->GetDeviceRemovedReason());
    if (checked!=(all ? 512u:16u) || pixels!=(all ? 0u:width*height)) ++bad;
    printf("R39_GPU level=%04x words=%u pixels=%u failures=%u\n",selected,checked,pixels,bad);
    return bad ? 1:0;
}
#endif
