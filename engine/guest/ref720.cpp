// MSVC x64. Build once with /DGENERATE720 d3dcompiler.lib and redirect
// stdout to shader720.h. Build again with /I<that directory> d3d11.lib.
// Default checks the highest public 11.x level. --fl110 requests only 11_0.
// --diagnostic-raster16 additionally expects the isolated 16x QA path on 11_0.
// --fractional checks UAV-only render extent without changing the default gate.
#include <windows.h>
#include <stdio.h>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE720
#include <d3dcompiler.h>
static bool emit(const char *name, const char *target, const char *src) {
    ComPtr<ID3DBlob> blob, error;
    if (FAILED(D3DCompile(src,strlen(src),nullptr,nullptr,nullptr,"main",target,
                          D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error))) {
        if (error) fprintf(stderr,"%s\n",(const char*)error->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    for (SIZE_T i=0;i<blob->GetBufferSize();i++)
        printf("%u,%s",((BYTE*)blob->GetBufferPointer())[i],i%32==31?"\n":"");
    puts("};"); return true;
}
int main() {
    return !(emit("vs720","vs_5_0",R"(
        float4 main(uint i:SV_VertexID):SV_Position {
            return float4(i==2?3:-1,i==1?3:-1,0,1);
        })") && emit("edge720","vs_5_0",R"(
        float4 main(uint i:SV_VertexID):SV_Position {
            return float4(i==2?1:-1,i==1?1:-1,0,1);
        })") && emit("ps720","ps_5_0",R"(
        RWByteAddressBuffer data:register(u0);
        void main(float4 p:SV_Position,uint bits:SV_Coverage) {
            data.InterlockedOr(4*((uint)p.x+4*(uint)p.y),bits);
        })") && emit("color720","ps_5_0",
        "uint4 main():SV_Target {return uint4(0x61,0xc7,0x92,0x53);}"));
}
#else
#include <d3d11_1.h>
#include <shader720.h>
static ComPtr<ID3D11Device1> dev;
static ComPtr<ID3D11DeviceContext1> ctx;
static unsigned checks, failures;
static bool diagnostic, fractional;
static void check(bool hit,const char *name,UINT index) {
    ++checks;
    if (!hit && ++failures<=20) printf("FAIL %s %u\n",name,index);
}
#define TRY(x) do { HRESULT hr_=(x); if(FAILED(hr_)){ ++failures;printf("FAIL line=%d hr=%08lx\n",__LINE__,hr_);return;} }while(0)
static D3D11_RASTERIZER_DESC1 raster(UINT samples) {
    D3D11_RASTERIZER_DESC1 r={};
    r.FillMode=D3D11_FILL_SOLID; r.CullMode=D3D11_CULL_NONE;
    r.DepthClipEnable=TRUE; r.ForcedSampleCount=samples;
    return r;
}
static D3D11_BLEND_DESC1 blend(UINT op, BYTE mask) {
    D3D11_BLEND_DESC1 b={};
    b.RenderTarget[0]={FALSE,TRUE,D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,
        D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,(D3D11_LOGIC_OP)op,mask};
    return b;
}
static void states() {
    const bool high=dev->GetFeatureLevel()==D3D_FEATURE_LEVEL_11_1;
    D3D11_FEATURE_DATA_D3D11_OPTIONS o={};
    TRY(dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&o,sizeof o));
    check(o.UAVOnlyRenderingForcedSampleCount!=0,"uav-only",0);
    check(o.OutputMergerLogicOp!=0,"logic",0);
    for (UINT n:{0u,1u,2u,3u,4u,8u,16u,32u,64u}) for (UINT m:{0u,1u}) {
        auto r=raster(n); r.MultisampleEnable=(BOOL)m;
        bool ok=n==0 || (n==1 && (!m||high)) || n==4 || n==8 || (n==16 && (high||diagnostic));
        ComPtr<ID3D11RasterizerState1> s;
        HRESULT h=dev->CreateRasterizerState1(&r,&s);
        check(h==(ok?S_OK:E_INVALIDARG) && !!s==ok,"create raster",2*n+m);
        check(dev->CreateRasterizerState1(&r,nullptr)==(ok?S_FALSE:E_INVALIDARG),"validate raster",2*n+m);
    }
    auto r=raster(4);
    r.FrontCounterClockwise=7; r.DepthClipEnable=-1; r.ScissorEnable=5;
    r.MultisampleEnable=2; r.AntialiasedLineEnable=3; r.DepthBias=-99; r.SlopeScaledDepthBias=0.75f;
    ComPtr<ID3D11RasterizerState1> rs,rs2;
    TRY(dev->CreateRasterizerState1(&r,&rs));
    D3D11_RASTERIZER_DESC1 got={}; rs->GetDesc1(&got);
    r.FrontCounterClockwise=r.DepthClipEnable=r.ScissorEnable=r.MultisampleEnable=r.AntialiasedLineEnable=TRUE;
    check(!memcmp(&r,&got,sizeof r),"canonical raster",0);
    TRY(dev->CreateRasterizerState1(&r,&rs2));
    check(rs.Get()==rs2.Get(),"raster cache",0);
    for (UINT k=0;k<5;k++) {
        auto b=blend(10,15);
        if (k==0) b.RenderTarget[0].BlendEnable=TRUE;
        if (k==1) b.IndependentBlendEnable=TRUE;
        if (k==2) b.RenderTarget[0].LogicOp=(D3D11_LOGIC_OP)16;
        if (k==3) b.RenderTarget[0].RenderTargetWriteMask=16;
        if (k==4) { b.IndependentBlendEnable=TRUE; b.RenderTarget[1].RenderTargetWriteMask=255; b.RenderTarget[0].LogicOpEnable=FALSE; }
        ComPtr<ID3D11BlendState1> s;
        check(dev->CreateBlendState1(&b,&s)==E_INVALIDARG && !s,"invalid blend",k);
    }
    for (UINT k=0;k<2;k++) {
        auto b=blend(10,5); b.RenderTarget[0].LogicOpEnable=k?7:0;
        b.RenderTarget[0].SrcBlend=D3D11_BLEND_SRC_ALPHA;
        b.RenderTarget[7].RenderTargetWriteMask=255;
        ComPtr<ID3D11BlendState1> s,s2;
        TRY(dev->CreateBlendState1(&b,&s));
        D3D11_BLEND_DESC1 read={};s->GetDesc1(&read);
        for (UINT j=0;j<8;j++) {
            auto &rt=read.RenderTarget[j];
            check(!rt.BlendEnable && rt.LogicOpEnable==(BOOL)k &&
                  rt.LogicOp==(k?D3D11_LOGIC_OP_XOR:D3D11_LOGIC_OP_NOOP) &&
                  rt.SrcBlend==D3D11_BLEND_ONE && rt.DestBlend==D3D11_BLEND_ZERO &&
                  rt.BlendOp==D3D11_BLEND_OP_ADD && rt.SrcBlendAlpha==D3D11_BLEND_ONE &&
                  rt.DestBlendAlpha==D3D11_BLEND_ZERO && rt.BlendOpAlpha==D3D11_BLEND_OP_ADD &&
                  rt.RenderTargetWriteMask==5,"canonical blend",8*k+j);
        }
        TRY(dev->CreateBlendState1(&read,&s2));
        check(s.Get()==s2.Get(),"blend cache",k);
    }
}
static void coverage() {
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs,edge;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(vs720,sizeof vs720,nullptr,&vs));
    TRY(dev->CreateVertexShader(edge720,sizeof edge720,nullptr,&edge));
    TRY(dev->CreatePixelShader(ps720,sizeof ps720,nullptr,&ps));
    ComPtr<ID3D11Buffer> buf,read;
    D3D11_BUFFER_DESC bd={64,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&buf));
    bd={64,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=16; ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u;
    TRY(dev->CreateUnorderedAccessView(buf.Get(),&ud,&u));
    D3D11_VIEWPORT vp={0,0,4,4,0,1}; D3D11_RECT sc={1,1,3,3};
    ctx->RSSetViewports(1,&vp);ctx->RSSetScissorRects(1,&sc);
    ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D11_DEPTH_STENCIL_DESC dd={}; dd.DepthFunc=D3D11_COMPARISON_ALWAYS;
    dd.FrontFace=dd.BackFace={D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_COMPARISON_ALWAYS};
    ComPtr<ID3D11DepthStencilState> ds;
    TRY(dev->CreateDepthStencilState(&dd,&ds)); ctx->OMSetDepthStencilState(ds.Get(),0);
    if (fractional) {
        // Leave the shaders, mask and UAV bound across RS-only transitions.
        // Native D3D11 excludes the fractional border, even at 16 samples.
        // Shrink the viewport within a pass, keeping one scissor rectangle
        // on the first draw so its writes cannot mask a leaking second draw.
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,1,u.GetAddressOf(),nullptr);
        for (UINT n:{1u,16u,4u,8u,16u,0u}) {
            if (n==16 && dev->GetFeatureLevel()<D3D_FEATURE_LEVEL_11_1 && !diagnostic) continue;
            auto rd=raster(n); rd.ScissorEnable=TRUE;
            ComPtr<ID3D11RasterizerState1> rs;
            TRY(dev->CreateRasterizerState1(&rd,&rs));
            ctx->RSSetState(rs.Get());
            const UINT zero[4]={};
            ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
            D3D11_RECT first={1,1,2,2},second={0,0,4,4};
            ctx->RSSetScissorRects(1,&first);
            vp.Width=vp.Height=4.0f;
            ctx->RSSetViewports(1,&vp);
            ctx->Draw(3,0);
            ctx->RSSetScissorRects(1,&second);
            vp.TopLeftX=vp.TopLeftY=1.0f;
            vp.Width=vp.Height=2.875f;
            ctx->RSSetViewports(1,&vp);
            ctx->Draw(3,0);
            vp.TopLeftX=vp.TopLeftY=0.0f;
            ctx->CopyResource(read.Get(),buf.Get());
            D3D11_MAPPED_SUBRESOURCE m={};
            TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
            auto v=(const UINT*)m.pData;
            printf("QA720 fractional n=%u center=%x right=%x bottom=%x corner=%x\n",n,v[5],v[7],v[13],v[15]);
            UINT full=(1u<<(n?n:1))-1;
            for(UINT j=0;j<16;j++) {
                bool inside=j%4>=1 && j%4<=2 && j/4>=1 && j/4<=2;
                check(v[j]==(inside?full:0u),"fractional",100*n+j);
            }
            ctx->Unmap(read.Get(),0);
        }
        ctx->ClearState();
        return;
    }
    for (UINT n:{0u,4u,1u,8u,16u}) {
        if (n==16 && dev->GetFeatureLevel()<D3D_FEATURE_LEVEL_11_1 && !diagnostic) continue;
        UINT full=(1u<<(n?n:1))-1;
        for (UINT k=0;k<6;k++) {
            UINT mask=k==0?0u:k==1?0xaaaau:k==2?0x5555u:~0u;
            auto rd=raster(n);rd.ScissorEnable=k==4;
            ComPtr<ID3D11RasterizerState1> rs;
            TRY(dev->CreateRasterizerState1(&rd,&rs));
            ctx->RSSetState(rs.Get());
            ctx->OMSetBlendState(nullptr,nullptr,mask);
            const UINT zero[4]={};
            ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
            ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,1,u.GetAddressOf(),nullptr);
            ctx->VSSetShader(k==5?edge.Get():vs.Get(),nullptr,0);
            ctx->Draw(3,0);
            ID3D11UnorderedAccessView *none=nullptr;
            ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,1,&none,nullptr);
            ctx->CopyResource(read.Get(),buf.Get());
            D3D11_MAPPED_SUBRESOURCE m={}; TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
            auto v=(const UINT*)m.pData;
            printf("QA720 n=%u case=%u diagonal=%x,%x,%x,%x\n",n,k,v[0],v[5],v[10],v[15]);
            for(UINT j=0;j<16;j++) {
                UINT x=j%4,y=j/4;
                UINT want=n>1 ? full&mask : 1;
                if (k==4 && (x==0||x==3||y==0||y==3)) want=0;
                if (k==5 && x>y) want=0;
                if (k==5 && x==y) {
                    // Edge locations may differ between hardware implementations.
                    check((v[j]&~full)==0 && (n<=1 || (v[j]!=0 && v[j]!=full)),"edge",100*n+j);
                } else check(v[j]==want,"coverage",1000*n+100*k+j);
            }
            ctx->Unmap(read.Get(),0);
        }
    }
}
static UINT logic(UINT op,UINT a,UINT b) {
    const UINT values[]={0,~0u,a,~a,b,~b,a&b,~(a&b),a|b,~(a|b),a^b,~(a^b),a&~b,~a&b,a|~b,~a|b};
    return values[op];
}
static void pixels() {
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(vs720,sizeof vs720,nullptr,&vs));
    TRY(dev->CreatePixelShader(color720,sizeof color720,nullptr,&ps));
    ComPtr<ID3D11Texture2D> rt,read;
    ComPtr<ID3D11RenderTargetView> view;
    D3D11_TEXTURE2D_DESC d={4,1,1,1,DXGI_FORMAT_R8G8B8A8_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(dev->CreateTexture2D(&d,nullptr,&rt));TRY(dev->CreateRenderTargetView(rt.Get(),nullptr,&view));
    d.BindFlags=0; d.Usage=D3D11_USAGE_STAGING; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(dev->CreateTexture2D(&d,nullptr,&read));
    D3D11_VIEWPORT vp={0,0,4,1,0,1};ctx->RSSetViewports(1,&vp);
    ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT dst[]={0,0xffffffff,0x12345678,0xf0ccaa33};
    for(UINT op=0;op<16;op++) for(UINT mask:{0u,5u,10u,15u,16u}) {
        auto b=blend(op,(BYTE)(mask==16?15:mask));
        ComPtr<ID3D11BlendState1> state;TRY(dev->CreateBlendState1(&b,&state));
        ctx->UpdateSubresource(rt.Get(),0,nullptr,dst,sizeof dst,0);
        ctx->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        ctx->OMSetBlendState(state.Get(),nullptr,mask==16?0u:~0u);ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);ctx->CopyResource(read.Get(),rt.Get());
        D3D11_MAPPED_SUBRESOURCE m={}; TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        UINT bits=0; for (UINT ch=0;ch<4;ch++) if(mask&(1u<<ch)) bits|=255u<<(ch*8);
        for(UINT j=0;j<4;j++) {
            UINT want=(logic(op,0x5392c761,dst[j])&bits)|(dst[j]&~bits);
            check(((UINT*)m.pData)[j]==want,"logic write",1000*op+10*mask+j);
        }
        ctx->Unmap(read.Get(),0);
    }
}
int main(int argc,char **argv) {
    bool low=false;
    for (int i=1;i<argc;i++) {
        if (!strcmp(argv[i],"--fl110")) low=true;
        else if (!strcmp(argv[i],"--diagnostic-raster16")) diagnostic=true;
        else if (!strcmp(argv[i],"--fractional")) fractional=true;
        else return 2;
    }
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    if (FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,
            levels+(low?1:0),low?1:2,D3D11_SDK_VERSION,&d,&level,&c))) return 2;
    if (FAILED(d.As(&dev))||FAILED(c.As(&ctx))) return 2;
    if ((low||diagnostic) && level!=D3D_FEATURE_LEVEL_11_0) return 2;
    if (fractional) {
        coverage();
        printf("QA720fractional level=%x checks=%u failures=%u diagnostic=%u\n",level,checks,failures,(UINT)diagnostic);
        return failures?1:0;
    }
    states();coverage();pixels();
    printf("QA720 level=%x checks=%u failures=%u diagnostic=%u\n",level,checks,failures,(UINT)diagnostic);
    return failures?1:0;
}
#endif
