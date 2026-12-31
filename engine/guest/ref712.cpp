// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE712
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
    return !(shader("fullscreen","vs_5_0",R"(
        float4 main(uint i:SV_VertexID):SV_Position {
            return float4(i==2?3:-1,i==1?3:-1,0,1);
        })") &&
      shader("color","ps_5_0","uint main():SV_Target {return 0x5392c761u;}") &&
      shader("mask","ps_5_0",R"(
        RWByteAddressBuffer data:register(u0);
        void main(float4 p:SV_Position,uint bits:SV_Coverage) {
            data.InterlockedOr(4*(uint)p.x,bits);
        })"));
}
#else
#include <d3d11_1.h>
#include <shader712.h>
static ComPtr<ID3D11Device1> dev;
static ComPtr<ID3D11DeviceContext1> ctx;
static unsigned checks,failures,skipped;
static void check(bool hit,const char *name,UINT index){
    checks++;
    if(!hit && ++failures<=15) printf("FAIL %s %u\n",name,index);
}
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL line=%d hr=%08lx\n",__LINE__,h);failures++;return;}}while(0)
static UINT logic(UINT op,UINT a,UINT b){
    const UINT values[]={0,~0u,a,~a,b,~b,a&b,~(a&b),a|b,~(a|b),a^b,~(a^b),a&~b,~a&b,a|~b,~a|b};
    return values[op];
}
static void pixels(){
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(fullscreen,sizeof(fullscreen),nullptr,&vs));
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
    const UINT dst[]={0,0xffffffff,0x12345678,0xf0ccaa33};
    for(UINT i=0;i<16;i++){
        D3D11_BLEND_DESC1 b={};
        b.RenderTarget[0]={FALSE,TRUE,D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,
            D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,(D3D11_LOGIC_OP)i,15};
        ComPtr<ID3D11BlendState1> state;
        TRY(dev->CreateBlendState1(&b,&state));
        ctx->UpdateSubresource(rt.Get(),0,nullptr,dst,sizeof(dst),0);
        ctx->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        ctx->OMSetBlendState(state.Get(),nullptr,~0u);
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->CopyResource(read.Get(),rt.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT j=0;j<4;j++)check(((UINT*)m.pData)[j]==logic(i,0x5392c761,dst[j]),"logic",4*i+j);
        ctx->Unmap(read.Get(),0);
    }
}

static void coverage() {
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(fullscreen,sizeof(fullscreen),nullptr,&vs));
    TRY(dev->CreatePixelShader(mask,sizeof(mask),nullptr,&ps));
    ComPtr<ID3D11Buffer> buf,read;
    D3D11_BUFFER_DESC bd={16,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&buf));
    bd={16,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=4;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u;
    TRY(dev->CreateUnorderedAccessView(buf.Get(),&ud,&u));
    D3D11_VIEWPORT vp={0,0,4,1,0,1};
    D3D11_RECT sc={1,0,3,1};
    ctx->RSSetViewports(1,&vp);
    ctx->RSSetScissorRects(1,&sc);
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D11_DEPTH_STENCIL_DESC dd={};
    dd.DepthFunc=D3D11_COMPARISON_ALWAYS;
    dd.FrontFace=dd.BackFace={D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_COMPARISON_ALWAYS};
    ComPtr<ID3D11DepthStencilState> depth;
    TRY(dev->CreateDepthStencilState(&dd,&depth));
    ctx->OMSetDepthStencilState(depth.Get(),0);
    for(UINT samples:{0u,1u,4u,8u,16u}){
        for(UINT clip=0;clip<2;clip++){
            D3D11_RASTERIZER_DESC1 rd={};
            rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
            rd.ForcedSampleCount=samples;rd.ScissorEnable=clip;
            ComPtr<ID3D11RasterizerState1> rs;
            HRESULT hr=dev->CreateRasterizerState1(&rd,&rs);
            if(samples==16&&hr==E_INVALIDARG&&dev->GetFeatureLevel()<D3D_FEATURE_LEVEL_11_1){
                skipped++;break;
            }
            TRY(hr);
            ctx->RSSetState(rs.Get());
            const UINT zero[4]={};
            ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
            ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,1,u.GetAddressOf(),nullptr);
            ctx->Draw(3,0);
            ID3D11UnorderedAccessView *none=nullptr;
            ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,1,&none,nullptr);
            ctx->CopyResource(read.Get(),buf.Get());
            D3D11_MAPPED_SUBRESOURCE m={};
            TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
            const UINT *v=(UINT*)m.pData;
            printf("QA712 samples=%u clip=%u coverage=%x,%x,%x,%x\n",samples,clip,v[0],v[1],v[2],v[3]);
            for(UINT k=0;k<4;k++)check(v[k]==(clip&&(k==0||k==3)?0u:(1u<<(samples?samples:1))-1u),"coverage",samples*10+k);
            ctx->Unmap(read.Get(),0);
        }
    }
}
static void formats(){
    for(UINT id:{28u,29u,30u,31u,32u,41u,42u,43u,85u,86u,115u}){
        DXGI_FORMAT fmt=(DXGI_FORMAT)id;
        UINT bits=0;
        TRY(dev->CheckFormatSupport(fmt,&bits));
        D3D11_FEATURE_DATA_FORMAT_SUPPORT2 f={fmt,0};
        TRY(dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2,&f,sizeof f));
        printf("QA712 fmt=%u support=%x support2=%x\n",id,bits,f.OutFormatSupport2);
        check((bits&D3D11_FORMAT_SUPPORT_TEXTURE2D)!=0,"2D",id);
        if(id==42||id==43||id==41)check((f.OutFormatSupport2&0xc0)==0xc0,"typed",id);
    }
}
int main(){
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;
    if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c)))return 2;
    if(FAILED(d.As(&dev))||FAILED(c.As(&ctx)))return 2;
    formats();pixels();coverage();
    printf("QA712 level=%x checks=%u failures=%u skipped=%u\n",level,checks,failures,skipped);
    return failures?1:skipped?4:0;
}
#endif
