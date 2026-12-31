// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE671
#include <d3dcompiler.h>
static bool shader(const char *name,const char *target,const char *src) {
    ComPtr<ID3DBlob> blob,error;
    if(FAILED(D3DCompile(src,strlen(src),nullptr,nullptr,nullptr,"main",target,
                         D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error))) {
        if(error) fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    for(size_t i=0;i<blob->GetBufferSize();++i)
        printf("%u,%s",((BYTE*)blob->GetBufferPointer())[i],i%32==31?"\n":"");
    puts("};");
    return true;
}
int main(){
#if defined(VIGIL_TEST_PACKED)
    return !(shader("writer","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        struct Output { float4 pos:SV_Position; float2 attr:TEXCOORD0; float2 x:TEXCOORD1; float2 y:TEXCOORD2; };
        Output main(uint i:SV_VertexID,uint j:SV_InstanceID) {
            data.InterlockedOr((j*4+i)*4,0xa0000000u+i);
            Output o;
            o.pos=float4(i==2?3:-1,i==1?3:-1,0,1);
            o.attr=float2(i==2?8:0,1);
            o.x=float2(2,4); o.y=float2(8,16);
            return o;
        })") &&
        shader("color","ps_5_0",R"(
            uint main(float4 p:SV_Position,float2 v:TEXCOORD0,float2 x:TEXCOORD1,float2 y:TEXCOORD2):SV_Target {
                return (uint)(v.x+v.y+x.x+x.y+y.x+y.y);
            })"));
#elif defined(VIGIL_TEST_MULTI)
    return !(shader("writer","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        struct Output { float4 pos:SV_Position; float4 attr:TEXCOORD0; float4 x:TEXCOORD1; float4 y:TEXCOORD2; };
        Output main(uint i:SV_VertexID,uint j:SV_InstanceID) {
            data.InterlockedOr((j*4+i)*4,0xa0000000u+i);
            Output o;
            o.pos=float4(i==2?3:-1,i==1?3:-1,0,1);
            o.attr=float4(i==2?8:0,1,2,4);
            o.x=float4(1,2,3,4); o.y=float4(4,3,2,1);
            return o;
        })") &&
        shader("color","ps_5_0",R"(
            uint main(float4 p:SV_Position,float4 v:TEXCOORD0,float4 x:TEXCOORD1,float4 y:TEXCOORD2):SV_Target {
                return (uint)(v.x+v.y+v.z+v.w+x.x+x.y+x.z+x.w+y.x+y.y+y.z+y.w);
            })"));
#elif defined(VIGIL_TEST_ATTRIBUTE)
    return !(shader("writer","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        struct Output { float4 pos:SV_Position; float4 attr:TEXCOORD0; };
        Output main(uint i:SV_VertexID,uint j:SV_InstanceID) {
            data.InterlockedOr((j*4+i)*4,0xa0000000u+i);
            Output o;
            o.pos=float4(i==2?3:-1,i==1?3:-1,0,1);
            o.attr=float4(i==2?8:0,1,2,4);
            return o;
        })") &&
        shader("color","ps_5_0",R"(
            uint main(float4 p:SV_Position,float4 v:TEXCOORD0):SV_Target {
                return (uint)(v.x+v.y+v.z+v.w);
            })"));
#else
    return !(shader("writer","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        float4 main(uint i:SV_VertexID,uint j:SV_InstanceID):SV_Position {
            data.InterlockedOr((j*4+i)*4,0xa0000000u+i);
            return float4(i==2?3:-1,i==1?3:-1,0,1);
        })") &&
        shader("color","ps_5_0","uint main():SV_Target {return 0x5392c761u;}"));
#endif
}
#else
#include <d3d11_1.h>
#if defined(VIGIL_TEST_PACKED)
#include <shader_packed.h>
#define EXPECT_PIXEL(i) (31u+(i))
#elif defined(VIGIL_TEST_MULTI)
#include <shader_multi.h>
#define EXPECT_PIXEL(i) (27u+(i))
#elif defined(VIGIL_TEST_ATTRIBUTE)
#include <shader_attr.h>
#define EXPECT_PIXEL(i) (7u+(i))
#else
#include <shader671.h>
#define EXPECT_PIXEL(i) 0x5392c761u
#endif
static ComPtr<ID3D11Device1> dev;
static ComPtr<ID3D11DeviceContext1> ctx;
static unsigned checks,failures;
static void check(bool hit,const char *name,UINT index){
    checks++;
    if(!hit && ++failures<=15) printf("FAIL %s %u\n",name,index);
}
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL line=%d hr=%08lx\n",__LINE__,h);failures++;return;}}while(0)
static void pixels(){
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(writer,sizeof(writer),nullptr,&vs));
    TRY(dev->CreatePixelShader(color,sizeof(color),nullptr,&ps));
    ComPtr<ID3D11Texture2D> rt,read;
    ComPtr<ID3D11RenderTargetView> view;
    D3D11_TEXTURE2D_DESC d={4,1,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(dev->CreateTexture2D(&d,nullptr,&rt));
    TRY(dev->CreateRenderTargetView(rt.Get(),nullptr,&view));
    d.BindFlags=0; d.Usage=D3D11_USAGE_STAGING; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(dev->CreateTexture2D(&d,nullptr,&read));
    D3D11_VIEWPORT vp={0,0,4,1,0,1};
    ctx->RSSetViewports(1,&vp);
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ComPtr<ID3D11Buffer> buf,rb,indices;
    D3D11_BUFFER_DESC bd={2048,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&buf));
    ComPtr<ID3D11UnorderedAccessView> u;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=512; ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    TRY(dev->CreateUnorderedAccessView(buf.Get(),&ud,&u));
    bd={2048,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&rb));
    ID3D11UnorderedAccessView *none=nullptr;
    const UINT ix[]={99,0,1,2};
    bd={sizeof(ix),D3D11_USAGE_IMMUTABLE,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={ix,0,0};
    TRY(dev->CreateBuffer(&bd,&init,&indices));
    ctx->IASetIndexBuffer(indices.Get(),DXGI_FORMAT_R32_UINT,0);
    for(UINT pass=0;pass<3;++pass){
        UINT zero[4]={};
        ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
        ctx->UpdateSubresource(rt.Get(),0,nullptr,zero,sizeof(zero),0);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(1,view.GetAddressOf(),nullptr,1,1,u.GetAddressOf(),nullptr);
        if(pass==1) ctx->DrawIndexedInstanced(3,2,1,0,0);
        else ctx->Draw(3,0);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
        ctx->CopyResource(read.Get(),rt.Get());
        ctx->CopyResource(rb.Get(),buf.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT i=0;i<4;++i){
            UINT got=((UINT*)m.pData)[i];
            if(got!=EXPECT_PIXEL(i)) printf("QA671 pass=%u pixel=%u got=%u expected=%u\n",pass,i,got,EXPECT_PIXEL(i));
            check(got==EXPECT_PIXEL(i),"raster",pass*4+i);
        }
        ctx->Unmap(read.Get(),0);
        TRY(ctx->Map(rb.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT i=0;i<8;++i)check(((UINT*)m.pData)[i]==((i<4||pass==1)&&i%4<3?0xa0000000u+i%4:0),"UAV",pass*8+i);
        ctx->Unmap(rb.Get(),0);
    }
}
int main(){
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},actual={};
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&actual,&c);
    if(FAILED(hr)||FAILED(d.As(&dev))||FAILED(c.As(&ctx)))return 2;
    pixels();
    printf("QA671 level=%x checks=%u failures=%u\n",actual,checks,failures);
    return failures?1:0;
}
#endif
