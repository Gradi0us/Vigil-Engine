// Off-screen, deterministic D3D11 raster and VS UAV test. See docs/R37-VALIDATE.md.
// Compile the shader header on the build host. The guest only imports d3d11.dll.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#ifdef R37_DXBC
#include <d3dcompiler.h>
int main() {
    // One oversized triangle. Interpolated texel centers are half a pixel
    // away from truncation boundaries. No draw-order-dependent side effects.
    static const char source[] = R"(
        struct Pixel {
            float4 pos : SV_Position;
            float2 uv : TEXCOORD0;
            float tag : TEXCOORD1;
        };
        #ifdef MARKER
        RWByteAddressBuffer marker : register(MARKER);
        #endif
        Pixel vs(uint id : SV_VertexID) {
            Pixel p;
            float2 corner = float2((id << 1) & 2, id & 2);
            p.pos = float4(corner * float2(2,-2) + float2(-1,1), 0.5, 1);
            p.uv = corner * float2(67,37);
            #ifdef MARKER
            marker.Store((id + 1) * 4, 0x84372100u + id);
            p.tag = 197;
            #else
            p.tag = 91;
            #endif
            return p;
        }
        float4 ps(Pixel p) : SV_Target {
            uint2 ij = (uint2)p.uv;
            return float4(ij.x, ij.y, p.tag, 255) / 255.0;
        }
    )";
    struct Variant { const char *name, *slot, *entry, *profile; };
    const Variant variants[] = {
        {"vs_plain", nullptr, "vs", "vs_5_0"},
        {"vs_low", "u1", "vs", "vs_5_0"},
        {"vs_high", "u63", "vs", "vs_5_0"},
        {"ps", nullptr, "ps", "ps_5_0"}
    };
    for (const auto &v : variants) {
        const D3D_SHADER_MACRO macros[] = {{"MARKER", v.slot}, {nullptr, nullptr}};
        ComPtr<ID3DBlob> blob, errors;
        HRESULT hr = D3DCompile(source, sizeof(source)-1, nullptr, v.slot ? macros : nullptr, nullptr,
                                v.entry, v.profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_WARNINGS_ARE_ERRORS,
                                0, &blob, &errors);
        if (FAILED(hr)) {
            fprintf(stderr, "%s hr=%08lx %s\n", v.name, hr,
                    errors ? static_cast<const char *>(errors->GetBufferPointer()) : "");
            return 1;
        }
        printf("static const unsigned char %s[] = {\n", v.name);
        const auto *bytes = static_cast<const BYTE *>(blob->GetBufferPointer());
        for (size_t i=0; i<blob->GetBufferSize(); ++i) printf("%u,%s", bytes[i], i%32==31 ? "\n" : "");
        puts("};");
    }
    return fflush(stdout) || ferror(stdout);
}
#else
#include <d3d11.h>
#include <r37_shaders.h>

static constexpr UINT width=67, height=37, words=5;
struct Test {
    const char *name;
    D3D11_RECT rect;
    bool indexed, indirect, empty, deferred;
};
static const Test tests[] = {
    {"direct",   {0,0,width,height}, false,false,false,false},
    {"indexed",  {3,2,65,34},        true, false,false,false},
    {"indirect", {1,4,53,36},        false,true, false,false},
    {"empty",    {0,0,width,height}, false,true, true, false},
    {"deferred", {5,6,66,37},        true, false,false,true}
};

static int blocked(const char *stage, HRESULT hr) {
    printf("R37_GFX stage=%s hr=%08lx blocked=1\n", stage, hr);
    return 4;
}
#define TRY(call) do { HRESULT status=(call); if (FAILED(status)) { \
    printf("FAIL line=%d hr=%08lx call=%s\n",__LINE__,status,#call); return 2; } } while(0)

int main(int argc, char **argv) {
    bool warp=false, low=false, uav1=false;
    for (int i=1;i<argc;++i) {
        if (!strcmp(argv[i],"--warp") && !warp) warp=true;
        else if (!strcmp(argv[i],"--fl110") && !low) low=true;
        else if (!strcmp(argv[i],"--uav1") && !uav1) uav1=true;
        else return 3;
    }
    const auto request=low ? D3D_FEATURE_LEVEL_11_0 : D3D_FEATURE_LEVEL_11_1;
    const UINT slot=uav1 ? 1 : low ? 0 : 63;
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    HRESULT hr=D3D11CreateDevice(nullptr,warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
                                nullptr,0,&request,1,D3D11_SDK_VERSION,&device,&level,&ctx);
    printf("R37_GFX driver=%s request=%04x selected=%04x vs_slot=%u hr=%08lx\n",
           warp ? "warp" : "hardware",request,level,slot,hr);
    if (hr==DXGI_ERROR_UNSUPPORTED || hr==E_INVALIDARG) return blocked("device",hr);
    TRY(hr);
    if (!device || !ctx || level!=request || device->GetFeatureLevel()!=request) {
        puts("FAIL device or wrong feature level");
        return 1;
    }
    const auto *code=slot==1 ? vs_low : slot==63 ? vs_high : vs_plain;
    const size_t bytes=slot==1 ? sizeof(vs_low) : slot==63 ? sizeof(vs_high) : sizeof(vs_plain);
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> pixel;
    hr=device->CreateVertexShader(code,bytes,nullptr,&vs);
    // Vertex UAV stores are an optional replay diagnostic when requesting only 11.0.
    if (hr==E_INVALIDARG && low && uav1) return blocked("CreateVertexShader",hr);
    TRY(hr);
    TRY(device->CreatePixelShader(ps,sizeof(ps),nullptr,&pixel));

    ComPtr<ID3D11Texture2D> target, readback;
    ComPtr<ID3D11RenderTargetView> rtv;
    D3D11_TEXTURE2D_DESC td={width,height,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},
                             D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(device->CreateTexture2D(&td,nullptr,&target));
    TRY(device->CreateRenderTargetView(target.Get(),nullptr,&rtv));
    td.Usage=D3D11_USAGE_STAGING;
    td.BindFlags=0;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(device->CreateTexture2D(&td,nullptr,&readback));
    ComPtr<ID3D11RasterizerState> raster;
    D3D11_RASTERIZER_DESC rd={};
    rd.FillMode=D3D11_FILL_SOLID;
    rd.CullMode=D3D11_CULL_NONE;
    rd.ScissorEnable=rd.DepthClipEnable=TRUE;
    TRY(device->CreateRasterizerState(&rd,&raster));

    // Index and indirect prefixes catch accidentally ignored nonzero offsets.
    const WORD indices[]={0,2,0,1};
    const UINT arguments[]={0,0,0,0, 3,1,0,0, 3,0,0,0};
    ComPtr<ID3D11Buffer> ib,args,marker,seen;
    ComPtr<ID3D11UnorderedAccessView> uav;
    D3D11_BUFFER_DESC bd={sizeof(indices),D3D11_USAGE_DEFAULT,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={indices,0,0};
    TRY(device->CreateBuffer(&bd,&init,&ib));
    bd={sizeof(arguments),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    init.pSysMem=arguments;
    TRY(device->CreateBuffer(&bd,&init,&args));
    if (slot) {
        bd={words*4,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,
            D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
        TRY(device->CreateBuffer(&bd,nullptr,&marker));
        bd={words*4,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
        TRY(device->CreateBuffer(&bd,nullptr,&seen));
        D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
        ud.Format=DXGI_FORMAT_R32_TYPELESS;
        ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        ud.Buffer.NumElements=words;
        ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
        TRY(device->CreateUnorderedAccessView(marker.Get(),&ud,&uav));
    }

    UINT pixels=0, guards=0, badPixels=0, badWords=0;
    for (const auto &test : tests) {
        ComPtr<ID3D11DeviceContext> draw;
        if (test.deferred) TRY(device->CreateDeferredContext(0,&draw));
        else draw=ctx;
        // Change the clear value between draws, including the empty draw. This
        // catches a stale readback or a silent no-op on the zero-instance path.
        const UINT seed=0x94150000u+pixels;
        const UINT clear[]={seed,seed,seed,seed};
        const FLOAT color[]={1, test.empty ? 1.0f : 0.0f, 1, 1};
        draw->ClearRenderTargetView(rtv.Get(),color);
        if (slot) {
            draw->ClearUnorderedAccessViewUint(uav.Get(),clear);
            draw->OMSetRenderTargetsAndUnorderedAccessViews(1,rtv.GetAddressOf(),nullptr,
                                                           slot,1,uav.GetAddressOf(),nullptr);
        } else draw->OMSetRenderTargets(1,rtv.GetAddressOf(),nullptr);
        draw->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        draw->VSSetShader(vs.Get(),nullptr,0);
        draw->PSSetShader(pixel.Get(),nullptr,0);
        draw->RSSetState(raster.Get());
        const D3D11_VIEWPORT vp={0,0,width,height,0,1};
        draw->RSSetViewports(1,&vp);
        draw->RSSetScissorRects(1,&test.rect);
        if (test.indexed) {
            draw->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);
            draw->DrawIndexed(3,1,0);
        } else if (test.indirect) draw->DrawInstancedIndirect(args.Get(),test.empty ? 32 : 16);
        else draw->Draw(3,0);
        ID3D11UnorderedAccessView *none=nullptr;
        if (slot) draw->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,slot,1,&none,nullptr);
        else draw->OMSetRenderTargets(0,nullptr,nullptr);
        if (test.deferred) {
            ComPtr<ID3D11CommandList> list;
            TRY(draw->FinishCommandList(FALSE,&list));
            ctx->ExecuteCommandList(list.Get(),FALSE);
        }
        ctx->CopyResource(readback.Get(),target.Get());
        if (slot) ctx->CopyResource(seen.Get(),marker.Get());

        D3D11_MAPPED_SUBRESOURCE image={};
        TRY(ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&image));
        if (!image.pData || image.RowPitch<4*width) {
            ctx->Unmap(readback.Get(),0);
            puts("FAIL invalid readback");
            return 2;
        }
        UINT mismatch=0, different=0, sum=2166136261u;
        for (UINT y=0; y<height; ++y) {
            const auto *row=reinterpret_cast<const UINT *>(static_cast<const BYTE *>(image.pData)+size_t(y)*image.RowPitch);
            for (UINT x=0; x<width; ++x) {
                const bool inside=!test.empty && LONG(x)>=test.rect.left && LONG(x)<test.rect.right &&
                                  LONG(y)>=test.rect.top && LONG(y)<test.rect.bottom;
                const UINT expected=inside ? (0xff000000u | ((slot ? 197u : 91u)<<16) | (y<<8) | x)
                                            : (test.empty ? 0xffffffffu : 0xffff00ffu);
                if (row[x]!=expected && mismatch++==0)
                    printf("R37_GFX case=%s xy=%u,%u expected=%08x actual=%08x\n",test.name,x,y,expected,row[x]);
                sum=(sum^row[x])*16777619u;
            }
        }
        ctx->Unmap(readback.Get(),0);
        pixels+=width*height;
        badPixels+=mismatch;
        if (slot) {
            D3D11_MAPPED_SUBRESOURCE map={};
            TRY(ctx->Map(seen.Get(),0,D3D11_MAP_READ,0,&map));
            if (!map.pData) {
                ctx->Unmap(seen.Get(),0);
                puts("FAIL null UAV data");
                return 2;
            }
            const auto *data=static_cast<const UINT *>(map.pData);
            for (UINT i=0;i<words;++i) {
                const UINT expected=(test.empty || i==0 || i+1==words) ? seed : 0x84372100u+i-1;
                if (data[i]!=expected && different++==0)
                    printf("R37_GFX case=%s word=%u expected=%08x actual=%08x\n",test.name,i,expected,data[i]);
            }
            ctx->Unmap(seen.Get(),0);
            guards+=words;
            badWords+=different;
        }
        printf("R37_GFX case=%s checksum=%08x pixel_mismatch=%u word_mismatch=%u\n",test.name,sum,mismatch,different);
    }
    TRY(device->GetDeviceRemovedReason());
    printf("R37_GFX level=%04x vs_slot=%u pixels=%u words=%u pixel_mismatch=%u word_mismatch=%u failures=%u blocked=0\n",
           level,slot,pixels,guards,badPixels,badWords,badPixels+badWords);
    return badPixels || badWords ? 1 : 0;
}
#endif
