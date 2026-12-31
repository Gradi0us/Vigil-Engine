// Standalone D3D11.1 capability and execution probe. Generator runs on Windows.
// Reuse exactly the same compiled shader bytecode on the reference and guest.
#include <windows.h>
#include <stdio.h>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE693
#include <d3dcompiler.h>
static const char src[] = R"(
RWByteAddressBuffer outBuf:register(u63);
struct Vertex { float4 p:SV_Position; };
struct Tess { float edges[3]:SV_TessFactor; float inside:SV_InsideTessFactor; };
Vertex vs(uint i:SV_VertexID) {
#if !defined(READ_ONLY_STAGES) && !defined(GS_ATOMIC)
    outBuf.InterlockedOr(0,1u<<i);
#endif
    Vertex v; v.p=float4(i==2?3:-1,i==1?3:-1,0,1);
#ifdef READ_ONLY_STAGES
    if(outBuf.Load(24)!=17)v.p.x+=10;
#endif
    return v;
}
Tess patch(InputPatch<Vertex,3> x) {
    Tess t; t.edges[0]=t.edges[1]=t.edges[2]=t.inside=1.0; return t;
}
[domain("tri")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("patch")]
Vertex hs(InputPatch<Vertex,3> x, uint i:SV_OutputControlPointID) {
    Vertex v=x[i];
#ifdef READ_ONLY_STAGES
    if(outBuf.Load(24)!=17)v.p.x+=10;
#else
    outBuf.InterlockedOr(4,1u<<i);
#endif
    return v;
}
[domain("tri")]
Vertex ds(Tess t,float3 b:SV_DomainLocation,const OutputPatch<Vertex,3> x) {
#ifdef READ_ONLY_STAGES
    if(outBuf.Load(24)!=17)b.x+=10;
#else
    outBuf.InterlockedOr(8,1);
#endif
    Vertex v; v.p=b.x*x[0].p + b.y*x[1].p + b.z*x[2].p; return v;
}
[maxvertexcount(3)]
void gs(triangle Vertex x[3],
#ifdef USE_PRIM_ID
    uint id:SV_PrimitiveID,
#endif
    inout TriangleStream<Vertex> stream) {
#ifdef READ_ONLY_STAGES
    if(outBuf.Load(24)!=17)return;
#else
#ifdef GS_ATOMIC
#ifdef USE_PRIM_ID
    outBuf.InterlockedAdd(12,id);
#else
    outBuf.InterlockedAdd(12,3);
#endif
#else
    outBuf.InterlockedOr(12,1);
#endif
#endif
    stream.Append(x[0]); stream.Append(x[1]); stream.Append(x[2]);
}
void ps(float4 p:SV_Position) {
    outBuf.InterlockedOr(16,1u<<((uint)p.x+2*(uint)p.y));
}
[numthreads(8,1,1)]
void cs(uint i:SV_GroupIndex) { outBuf.InterlockedOr(20,1u<<i); }
)";
int main(){
    for(const char *s:{"vs","hs","ds","gs","ps","cs"}){
        char target[16];sprintf_s(target,"%s_5_0",s);
        ComPtr<ID3DBlob> data,err;
        const D3D_SHADER_MACRO macros[]={
#ifdef TEST_READ693
            {"READ_ONLY_STAGES","1"},
#endif
#ifdef TEST_GS693
            {"GS_ATOMIC","1"},
#ifdef TEST_PID
            {"USE_PRIM_ID","1"},
#endif
#endif
            {nullptr,nullptr}};
        if(FAILED(D3DCompile(src,sizeof(src)-1,nullptr,macros,nullptr,s,target,
                             D3DCOMPILE_ENABLE_STRICTNESS,0,&data,&err))){
            if(err) fprintf(stderr,"%s\n",(const char*)err->GetBufferPointer());
            return 1;
        }
        printf("static const unsigned char code_%s[]={\n",s);
        for(size_t i=0;i<data->GetBufferSize();++i)
            printf("%u,%s",((BYTE*)data->GetBufferPointer())[i],i%32==31?"\n":"");
        puts("};");
    }
    return 0;
}
#else
#include <d3d11_1.h>
#ifdef TEST_READ693
#include <shader693read.h>
#elif defined(TEST_GS693)
#ifdef TEST_PID
#include <shader693pid.h>
#else
#include <shader693gs.h>
#endif
#else
#include <shader693.h>
#endif
static unsigned checks, failures, blocked;
static void check(bool ok,const char *name,unsigned id) {
    checks++;
    if(!ok){ failures++; printf("FAIL693 test=%s id=%u\n",name,id); }
}
#define TRY(x) do {HRESULT hr_=(x); if(FAILED(hr_)){ failures++;printf("FAIL693 line=%d hr=%08lx\n",__LINE__,hr_);return;}}while(0)
static void pipeline(ID3D11Device1 *d, ID3D11DeviceContext1 *c,bool subset){
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11HullShader> hs;
    ComPtr<ID3D11DomainShader> ds;
    ComPtr<ID3D11GeometryShader> gs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ComputeShader> cs;
    HRESULT h[]={
        d->CreateVertexShader(code_vs,sizeof(code_vs),nullptr,&vs),
        d->CreateHullShader(code_hs,sizeof(code_hs),nullptr,&hs),
        d->CreateDomainShader(code_ds,sizeof(code_ds),nullptr,&ds),
        d->CreateGeometryShader(code_gs,sizeof(code_gs),nullptr,&gs),
        d->CreatePixelShader(code_ps,sizeof(code_ps),nullptr,&ps),
        d->CreateComputeShader(code_cs,sizeof(code_cs),nullptr,&cs)};
    bool ready=true;
    for(unsigned i=0;i<6;++i){
        static const char *names[]={"VS","HS","DS","GS","PS","CS"};
        printf("QA693 stage=%s hr=%08lx\n",names[i],h[i]);
#ifdef TEST_GS693
        if(i==1 || i==2)continue;
#else
        if(subset && i>=1 && i<=3)continue;
#endif
        check(SUCCEEDED(h[i]),"create_shader",i);
        if(FAILED(h[i])) ready=false;
    }
    if(!ready) {blocked++; return;}
    ComPtr<ID3D11Buffer> b,staging;
    D3D11_BUFFER_DESC bd={32,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&b));
    bd.Usage=D3D11_USAGE_STAGING;bd.BindFlags=0;bd.MiscFlags=0;bd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(d->CreateBuffer(&bd,nullptr,&staging));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=8;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u;
    TRY(d->CreateUnorderedAccessView(b.Get(),&ud,&u));
    D3D11_RASTERIZER_DESC1 rd={};
    rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState1> rs;
    TRY(d->CreateRasterizerState1(&rd,&rs));
    D3D11_VIEWPORT vp={0,0,2,2,0,1};
    c->RSSetState(rs.Get());c->RSSetViewports(1,&vp);
    c->IASetPrimitiveTopology(subset?D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST:D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
    c->VSSetShader(vs.Get(),nullptr,0);
    if(!subset){c->HSSetShader(hs.Get(),nullptr,0);
    c->DSSetShader(ds.Get(),nullptr,0);c->GSSetShader(gs.Get(),nullptr,0);}
    c->PSSetShader(ps.Get(),nullptr,0);
#ifdef TEST_READ693
    UINT initial[8]={0,0,0,0,0,0,17,0};
    c->UpdateSubresource(b.Get(),0,nullptr,initial,0,0);
#else
    UINT zero[4]={};
    c->ClearUnorderedAccessViewUint(u.Get(),zero);
#endif
    c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,u.GetAddressOf(),nullptr);
#ifdef TEST_GS693
    c->GSSetShader(gs.Get(),nullptr,0);
    c->Draw(3,0);
    c->DrawInstanced(6,3,0,0);
    const UINT indices[]={0,1,2,0,1,2};
    D3D11_BUFFER_DESC ibd={sizeof(indices),D3D11_USAGE_IMMUTABLE,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA idata={indices,0,0};
    ComPtr<ID3D11Buffer> ib;
    TRY(d->CreateBuffer(&ibd,&idata,&ib));
    c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    c->DrawIndexedInstanced(6,2,0,0,0);
    const UINT args[]={0,6,2,0,0, 6,3,0,0,0, 0,1,0,0};
    D3D11_BUFFER_DESC ad={sizeof(args),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    D3D11_SUBRESOURCE_DATA init={args,0,0};
    ComPtr<ID3D11Buffer> indirect;
    TRY(d->CreateBuffer(&ad,&init,&indirect));
    c->DrawInstancedIndirect(indirect.Get(),4);
    c->DrawIndexedInstancedIndirect(indirect.Get(),20);
    c->DrawInstancedIndirect(indirect.Get(),40);
#ifdef TEST_STRIP
    auto verify=[&](UINT index, UINT primitives, UINT instances) {
        ID3D11UnorderedAccessView *none=nullptr;
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,&none,nullptr);
        c->CopyResource(staging.Get(),b.Get());
        D3D11_MAPPED_SUBRESOURCE read={};
        TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&read));
#ifdef TEST_PID
        UINT want=(UINT)(((UINT64)primitives*(primitives-1)/2)*instances);
#else
        UINT want=3*primitives*instances;
#endif
        UINT actual=((UINT*)read.pData)[3];
        printf("QA693 case=%u actual=%u expected=%u\n",index,actual,want);
        check(actual==want,"sum",index);
        c->Unmap(staging.Get(),0);
        c->ClearUnorderedAccessViewUint(u.Get(),zero);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,u.GetAddressOf(),nullptr);
    };
    c->ClearUnorderedAccessViewUint(u.Get(),zero);
    const UINT large[]={196608,1,0,0, 3,65536,0,0, 10,2,1,0,0};
    ad.ByteWidth=sizeof(large);init.pSysMem=large;
    ComPtr<ID3D11Buffer> big;
    TRY(d->CreateBuffer(&ad,&init,&big));
    c->DrawInstancedIndirect(big.Get(),0);verify(1,65536,1);
    c->DrawInstancedIndirect(big.Get(),16);verify(2,1,65536);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    c->DrawInstanced(7,3,0,0);verify(3,5,3);
    for(UINT width:{2u,4u}){
        const UINT ind32[]={77,0,1,2,3,~0u,~0u,0,1,2,3};
        const USHORT ind16[]={77,0,1,2,3,65535,65535,0,1,2,3};
        ibd.ByteWidth=11*width;
        idata.pSysMem=width==2?(const void*)ind16:(const void*)ind32;
        ComPtr<ID3D11Buffer> strip;
        TRY(d->CreateBuffer(&ibd,&idata,&strip));
        c->IASetIndexBuffer(strip.Get(),width==2?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R32_UINT,0);
        c->DrawIndexedInstanced(10,3,1,0,0);verify(4+width,4,3);
        c->DrawIndexedInstancedIndirect(big.Get(),32);verify(5+width,4,2);
    }
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->Draw(6,0);
#endif
#else
    c->Draw(3,0);
#endif
    c->ClearState();
    c->CSSetShader(cs.Get(),nullptr,0);
    c->CSSetUnorderedAccessViews(63,1,u.GetAddressOf(),nullptr);
    c->Dispatch(1,1,1);
    c->ClearState();
    c->CopyResource(staging.Get(),b.Get());
    D3D11_MAPPED_SUBRESOURCE m={};
    TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
    UINT expected[]={7,7,1,1,15,255,0,0};
#ifdef TEST_READ693
    expected[0]=expected[1]=expected[2]=expected[3]=0;
    expected[6]=17;
#endif
    if(subset)expected[1]=expected[2]=expected[3]=0;
#ifdef TEST_GS693
    expected[0]=0;
#ifdef TEST_PID
    expected[3]=1;
#elif defined(TEST_STRIP)
    expected[3]=6;
#else
    expected[3]=3*(1+2*3+2*2+2*3+2*2);
#endif
    printf("QA693 geometry_sum=%u pixels=%u\n",((UINT*)m.pData)[3],((UINT*)m.pData)[4]);
#endif
#ifdef TEST_ALL693
    for(unsigned i=0;i<6;++i)printf("QA693 word=%u got=%u expected=%u\n",i,((UINT*)m.pData)[i],expected[i]);
#endif
    for(unsigned i=0;i<8;++i) check(((UINT*)m.pData)[i]==expected[i],"stage_bits",i);
    c->Unmap(staging.Get(),0);
}
static void features(ID3D11Device1 *d,bool full){
    D3D11_FEATURE_DATA_D3D11_OPTIONS opt={};
    TRY(d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opt,sizeof(opt)));
    printf("QA693 logic=%d partial=%d offset=%d copy=%d forced_mrt=%d\n",
        opt.OutputMergerLogicOp,opt.ConstantBufferPartialUpdate,opt.ConstantBufferOffsetting,
        opt.CopyWithOverlap,opt.MultisampleRTVWithForcedSampleCountOne);
    if(full){
        check(opt.OutputMergerLogicOp,"logic",0);
        check(opt.ConstantBufferPartialUpdate,"partial",0);
        check(opt.ConstantBufferOffsetting,"offset",0);
    }
    D3D11_FEATURE_DATA_D3D11_OPTIONS1 more={};
    HRESULT hr=d->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS1,&more,sizeof(more));
    printf("QA693 optional_hr=%08lx tiled=%d minmax=%d\n",hr,(int)more.TiledResourcesTier,more.MinMaxFiltering);
    for(UINT n:{0u,1u,4u,8u,16u}) {
        D3D11_RASTERIZER_DESC1 rd={};
        rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
        rd.ForcedSampleCount=n;
        ComPtr<ID3D11RasterizerState1> rs;
        hr=d->CreateRasterizerState1(&rd,&rs);
        printf("QA693 forced=%u hr=%08lx\n",n,hr);
        if(full || n<16)check(SUCCEEDED(hr)&&rs.Get(),"forced",n);
        if(rs){ D3D11_RASTERIZER_DESC1 result={};rs->GetDesc1(&result);check(result.ForcedSampleCount==n,"forced_desc",n); }
    }
    for(auto fmt:{DXGI_FORMAT_B5G6R5_UNORM,DXGI_FORMAT_B5G5R5A1_UNORM,DXGI_FORMAT_B4G4R4A4_UNORM,
                  DXGI_FORMAT_B8G8R8A8_UNORM,DXGI_FORMAT_BC1_UNORM,DXGI_FORMAT_BC2_UNORM,
                  DXGI_FORMAT_BC3_UNORM,DXGI_FORMAT_BC4_UNORM,DXGI_FORMAT_BC5_UNORM,
                  DXGI_FORMAT_BC6H_UF16,DXGI_FORMAT_BC7_UNORM,DXGI_FORMAT_R32_FLOAT,
                  DXGI_FORMAT_R32_UINT,DXGI_FORMAT_R32_SINT}){
        UINT flags=0;
        hr=d->CheckFormatSupport(fmt,&flags);
        bool typed=fmt==DXGI_FORMAT_R32_FLOAT||fmt==DXGI_FORMAT_R32_UINT||fmt==DXGI_FORMAT_R32_SINT;
        UINT required=D3D11_FORMAT_SUPPORT_TEXTURE2D|(typed?D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW:D3D11_FORMAT_SUPPORT_SHADER_SAMPLE);
        bool bpp16=fmt==DXGI_FORMAT_B5G6R5_UNORM||fmt==DXGI_FORMAT_B5G5R5A1_UNORM||fmt==DXGI_FORMAT_B4G4R4A4_UNORM;
        if(!full&&bpp16&&((flags&required)!=required))continue;
        check(SUCCEEDED(hr)&&(flags&required)==required,"format",fmt);
        ComPtr<ID3D11Texture2D> tex;
        D3D11_TEXTURE2D_DESC td={8,8,1,1,fmt,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0};
        if(typed)td.BindFlags|=D3D11_BIND_UNORDERED_ACCESS;
        check(SUCCEEDED(d->CreateTexture2D(&td,nullptr,&tex))&&tex.Get(),"texture",fmt);
        if(!tex) continue;
        ComPtr<ID3D11ShaderResourceView> srv;
        check(SUCCEEDED(d->CreateShaderResourceView(tex.Get(),nullptr,&srv))&&srv.Get(),"srv",fmt);
        if(typed){
            ComPtr<ID3D11UnorderedAccessView> view;
            check(SUCCEEDED(d->CreateUnorderedAccessView(tex.Get(),nullptr,&view))&&view.Get(),"typed_uav",fmt);
        }
    }
}
int main(){
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},actual={};
    ComPtr<ID3D11Device> base;
    ComPtr<ID3D11DeviceContext> context;
    HRESULT only=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,1,
        D3D11_SDK_VERSION,&base,&actual,&context);
    printf("QA693 only=%08lx selected=%x\n",only,actual);
    if(SUCCEEDED(only))check(base&&context&&actual==levels[0]&&base->GetFeatureLevel()==levels[0],"only",0);
    else check(!base&&!context,"failed_output",0);
    context.Reset();base.Reset();
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,
        D3D11_SDK_VERSION,&base,&actual,&context);
    if(FAILED(hr)||!base||!context){printf("FAIL693 fallback=%08lx\n",hr);return 2;}
    bool full=actual==levels[0];
    check((full||actual==levels[1])&&base->GetFeatureLevel()==actual,"level",actual);
    check(full==SUCCEEDED(only),"consistent_level",actual);
    ComPtr<ID3D11Device1> dev;
    ComPtr<ID3D11DeviceContext1> ctx;
    if(FAILED(base.As(&dev))||FAILED(context.As(&ctx))){puts("FAIL693 missing_device1");return 2;}
    features(dev.Get(),full);
#if defined(TEST_READ693)
    puts("QA693 pre_raster_read_only");
    pipeline(dev.Get(),ctx.Get(),false);
#elif defined(TEST_GS693)
    pipeline(dev.Get(),ctx.Get(),true);
#elif defined(TEST_ALL693)
    puts("QA693 diagnostic_all_stages");
    pipeline(dev.Get(),ctx.Get(),false);
#elif defined(TEST_SUBSET693)
    puts("QA693 subset=VS_PS_CS");
    pipeline(dev.Get(),ctx.Get(),true);
#else
    if(full)pipeline(dev.Get(),ctx.Get(),false);
    else blocked++;
#endif
    printf("QA693 level=%x checks=%u failures=%u blocked=%u\n",actual,checks,failures,blocked);
    return failures?1:blocked?4:0;
}
#endif
