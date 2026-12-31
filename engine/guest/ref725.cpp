// Exercise all 128 user VS SRVs while indexed vertex fetch, UAV stores and
// raster output are live. Internal replay descriptors must not alias t0..t127.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
static constexpr unsigned slots=128, vertices=3;
#ifdef GENERATE725
#include <d3dcompiler.h>
#include <string>
static bool emit(const char *name, const char *profile, const std::string &source) {
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(D3DCompile(source.data(),source.size(),nullptr,nullptr,nullptr,"main",profile,
                          D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors))) {
        if (errors) fprintf(stderr,"%s\n",(const char *)errors->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    const BYTE *bytes=(const BYTE *)code->GetBufferPointer();
    for (size_t k=0;k<code->GetBufferSize();k++) printf("%u,%s",bytes[k],k%32==31?"\n":"");
    puts("};");
    return true;
}
int main() {
    std::string declarations, reads;
    for (unsigned k=0;k<slots;k++) {
        std::string n=std::to_string(k);
        declarations+="ByteAddressBuffer src"+n+":register(t"+n+");\n";
        reads+="v=src"+n+".Load(i*4); dst.Store(4*(1+i*128+"+n+"),v ^ key); tag+=v*("+n+"+1);\n";
    }
    return !(emit("vs725","vs_5_0",declarations+R"(
        RWByteAddressBuffer dst:register(u1);
        void main(uint key:KEY, uint i:SV_VertexID, out float4 p:SV_Position,
                  out nointerpolation uint tag:TEXCOORD0) {
            p=float4(i==2?3:-1,i==1?3:-1,0.25,1);
            uint v;
            tag=key;
        )"+reads+"}") && emit("ps725","ps_5_0",R"(
        uint main(float4 p:SV_Position, nointerpolation uint tag:TEXCOORD0):SV_Target {
            return tag+(uint)p.x+4*(uint)p.y;
        })"));
}
#else
#include <d3d11_1.h>
#include <shader725.h>
#define TRY(x) do { HRESULT hr_=(x); if (FAILED(hr_)) { printf("FAIL725 line=%d hr=%08lx\n",__LINE__,hr_); return 2; } } while(0)
static UINT checks, failures;
static void check(UINT actual, UINT expected, UINT pass, const char *what, UINT index) {
    checks++;
    if (actual!=expected && ++failures<=16)
        printf("FAIL725 pass=%u %s[%u] got=%08x expected=%08x\n",pass,what,index,actual,expected);
}
int main(int argc, char **argv) {
    if (argc>2 || (argc==2 && strcmp(argv[1],"--probe"))) return 3;
    const UINT probe=argc==2;
    const D3D_FEATURE_LEVEL request=probe ? D3D_FEATURE_LEVEL_11_0 : D3D_FEATURE_LEVEL_11_1;
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    printf("QA725 requested=%x probe=%u\n",request,probe);
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&request,1,
                                 D3D11_SDK_VERSION,&dev,&level,&ctx);
    if (FAILED(hr)) {
        printf("QA725 level=%x checks=0 failures=0 blocked=1 probe=%u hr=%08lx\n",level,probe,hr);
        return 4;
    }
    check(level,request,0,"returned",0);
    check(dev->GetFeatureLevel(),request,0,"device",0);
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(vs725,sizeof vs725,nullptr,&vs));
    TRY(dev->CreatePixelShader(ps725,sizeof ps725,nullptr,&ps));
    const D3D11_INPUT_ELEMENT_DESC input={"KEY",0,DXGI_FORMAT_R32_UINT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0};
    ComPtr<ID3D11InputLayout> layout;
    TRY(dev->CreateInputLayout(&input,1,vs725,sizeof vs725,&layout));
    const UINT keys[vertices]={0x21110000,0x22660000,0x33aa0000};
    const UINT indices[vertices]={2,0,1};
    ComPtr<ID3D11Buffer> vb,ib;
    D3D11_BUFFER_DESC bd={sizeof keys,D3D11_USAGE_IMMUTABLE,D3D11_BIND_VERTEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={keys,0,0};
    TRY(dev->CreateBuffer(&bd,&init,&vb));
    bd.BindFlags=D3D11_BIND_INDEX_BUFFER;
    init.pSysMem=indices;
    TRY(dev->CreateBuffer(&bd,&init,&ib));
    const UINT stride=sizeof(UINT),offset=0;
    ctx->IASetVertexBuffers(0,1,vb.GetAddressOf(),&stride,&offset);
    ctx->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    ctx->IASetInputLayout(layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ComPtr<ID3D11ShaderResourceView> views[slots];
    UINT data[slots][vertices];
    bd={sizeof data[0],D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,
        D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    D3D11_SHADER_RESOURCE_VIEW_DESC sd={};
    sd.Format=DXGI_FORMAT_R32_TYPELESS;
    sd.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
    sd.BufferEx.NumElements=vertices;
    sd.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
    for (UINT k=0;k<slots;k++) {
        for (UINT i=0;i<vertices;i++) data[k][i]=0x1000u+i*4096u+k*17u;
        init.pSysMem=data[k];
        ComPtr<ID3D11Buffer> src;
        TRY(dev->CreateBuffer(&bd,&init,&src));
        TRY(dev->CreateShaderResourceView(src.Get(),&sd,&views[k]));
    }
    constexpr UINT words=slots*vertices+2;
    ComPtr<ID3D11Buffer> dst,copy;
    bd={words*4,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,
        D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&dst));
    bd={words*4,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&copy));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;
    ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=words;
    ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> uav;
    TRY(dev->CreateUnorderedAccessView(dst.Get(),&ud,&uav));
    D3D11_TEXTURE2D_DESC td={4,4,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    ComPtr<ID3D11Texture2D> image,read;
    ComPtr<ID3D11RenderTargetView> color;
    TRY(dev->CreateTexture2D(&td,nullptr,&image));
    TRY(dev->CreateRenderTargetView(image.Get(),nullptr,&color));
    td.Usage=D3D11_USAGE_STAGING;
    td.BindFlags=0;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(dev->CreateTexture2D(&td,nullptr,&read));
    D3D11_VIEWPORT vp={0,0,4,4,0,1};
    ctx->RSSetViewports(1,&vp);
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->PSSetShader(ps.Get(),nullptr,0);

    for (UINT pass=0;pass<2;pass++) {
        const UINT flip=pass ? slots-1 : 0;
        UINT expected[words];
        for (UINT j=0;j<words;j++) expected[j]=0xdead0000u+j+pass*0x1000;
        ctx->UpdateSubresource(dst.Get(),0,nullptr,expected,0,0);
        ID3D11ShaderResourceView *bound[slots], *actual[slots]={};
        UINT tag=keys[indices[0]];
        for (UINT k=0;k<slots;k++) {
            bound[k]=views[k^flip].Get();
            tag+=data[k^flip][indices[0]]*(k+1);
            for (UINT i=0;i<vertices;i++) expected[1+i*slots+k]=data[k^flip][i]^keys[i];
        }
        ctx->VSSetShaderResources(0,slots,bound);
        const float clear[4]={};
        ctx->ClearRenderTargetView(color.Get(),clear);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(1,color.GetAddressOf(),nullptr,1,1,uav.GetAddressOf(),nullptr);
        ctx->DrawIndexed(vertices,0,0);
        ctx->VSGetShaderResources(0,slots,actual);
        for (UINT k=0;k<slots;k++) {
            check(actual[k]==bound[k],1,pass,"binding",k);
            if (actual[k]) actual[k]->Release();
        }
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->CopyResource(copy.Get(),dst.Get());
        ctx->CopyResource(read.Get(),image.Get());
        D3D11_MAPPED_SUBRESOURCE mapped={};
        TRY(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&mapped));
        for (UINT j=0;j<words;j++) check(((const UINT *)mapped.pData)[j],expected[j],pass,"word",j);
        ctx->Unmap(copy.Get(),0);
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&mapped));
        for (UINT y=0;y<4;y++) for (UINT x=0;x<4;x++) {
            UINT value;
            memcpy(&value,(const BYTE *)mapped.pData+y*mapped.RowPitch+4*x,4);
            check(value,tag+4*y+x,pass,"pixel",4*y+x);
        }
        ctx->Unmap(read.Get(),0);
        printf("QA725 pass=%u srv=%u reversed=%u failed=%u\n",pass,slots,pass,failures);
    }
    TRY(dev->GetDeviceRemovedReason());
    printf("QA725 level=%x checks=%u failures=%u blocked=0 probe=%u\n",level,checks,failures,probe);
    return failures?1:0;
}
#endif
