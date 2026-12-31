// Standalone D3D11.1 capability and execution probe. Generator runs on Windows.
// Reuse exactly the same compiled shader bytecode on the reference and guest.
#include <windows.h>
#include <stdio.h>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE700
#include <d3dcompiler.h>
static const char src[] = R"(
RWByteAddressBuffer outBuf:register(u63);
struct Vertex { float4 p:SV_Position; float4 a:TEXCOORD0; float4 b:TEXCOORD1; float4 c:TEXCOORD2;
#ifdef WIDE
float4 d:TEXCOORD3; float4 e:TEXCOORD4; float4 f:TEXCOORD5; float4 g:TEXCOORD6;
#endif
 };
struct Tess { float edges[3]:SV_TessFactor; float inside:SV_InsideTessFactor; };
Vertex vs(float2 p:POSITION,float4 color:COLOR,
#ifdef MANY
    uint4 data[MANY]:TEXCOORD,
#endif
    uint i:SV_VertexID,uint j:SV_InstanceID) {
#ifdef MANY
    uint sum=0;
    [unroll] for(uint k=0;k<MANY;k++) sum+=(k+1)*data[k][k%4];
    outBuf.InterlockedOr(20,(sum==(MANY*(MANY+1)/2)*(j+1)?(1u<<j):128u)<<24);
#endif
    outBuf.InterlockedOr(0,1u<<(i+j*4));
    uint ticket;
    outBuf.InterlockedAdd(24,1,ticket);
    outBuf.InterlockedOr(28,1u<<ticket);
    Vertex v;
    v.p=float4(p,0,1); v.a=color; v.b=color.wzyx; v.c=color.zwxy;
#ifdef WIDE
    v.d=color.yzwx; v.e=color.zxyw; v.f=color.wxyz; v.g=color;
#endif
    return v;
}
#ifdef PREFLIGHT
#ifdef DYNAMIC
cbuffer Params : register(b0) {float4 factors[2];};
Tess patch2(InputPatch<Vertex,3> x,uint pid:SV_PrimitiveID) {
    Tess t;
    t.edges[0]=factors[pid].x;t.edges[1]=factors[pid].y;
    t.edges[2]=factors[pid].z;t.inside=factors[pid].w;
    return t;
}
#else
Tess patch2(InputPatch<Vertex,3> x) {
    Tess t; t.edges[0]=t.edges[1]=t.edges[2]=t.inside=FACTOR; return t;
}
#endif
[domain("tri")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("patch2")]
Vertex hs2(InputPatch<Vertex,3> x,uint i:SV_OutputControlPointID) {
    uint old;
    outBuf.InterlockedAdd(4,1,old);
    outBuf.InterlockedOr(28,1u<<(old+6));
    return x[i];
}
#endif
Tess patch(InputPatch<Vertex,3> x) {
    Tess t; t.edges[0]=t.edges[1]=t.edges[2]=t.inside=1.0; return t;
}
[domain("tri")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("patch")]
Vertex hs(InputPatch<Vertex,3> x,uint i:SV_OutputControlPointID) {
#ifdef STEPS
    uint old;
    outBuf.InterlockedAdd(4,2,old);
    outBuf.InterlockedOr(28,1u<<(old+0));
#elif defined(RETURNS)
    uint old;
    outBuf.InterlockedAdd(4,1,old);
    outBuf.InterlockedOr(28,1u<<(old+6));
#else
    outBuf.InterlockedAdd(4,2);
#endif
    return x[i];
}
[domain("tri")]
Vertex ds(Tess t,float3 b:SV_DomainLocation,const OutputPatch<Vertex,3> x) {
#ifdef STEPS
    uint old;
    outBuf.InterlockedAdd(8,3,old);
    outBuf.InterlockedOr(28,1u<<(old+12));
#elif defined(RETURNS)
    uint old;
    outBuf.InterlockedAdd(8,1,old);
    outBuf.InterlockedOr(28,1u<<(old+12));
#else
    outBuf.InterlockedOr(8,1);
#endif
    Vertex v=x[0];
    v.p=b.x*x[0].p+b.y*x[1].p+b.z*x[2].p;
    return v;
}
[maxvertexcount(3)]
void gs(triangle Vertex x[3],inout TriangleStream<Vertex> stream) {
#ifdef STEPS
    uint old;
    outBuf.InterlockedAdd(12,5,old);
    outBuf.InterlockedOr(28,1u<<(old+18));
#elif defined(RETURNS)
    uint old;
    outBuf.InterlockedAdd(12,1,old);
    outBuf.InterlockedOr(28,1u<<(old+18));
#else
    outBuf.InterlockedOr(12,1);
#endif
    stream.Append(x[0]);stream.Append(x[1]);stream.Append(x[2]);
}
void ps(Vertex v) {
    outBuf.InterlockedOr(16,1u<<((uint)v.p.x+2*(uint)v.p.y));
#ifdef WIDE
    outBuf.InterlockedOr(20,(uint)round(v.d.x*255)|((uint)round(v.e.x*255)<<8)|((uint)round(v.f.x*255)<<16)|((uint)round(v.g.x*255)<<24));
#else
    outBuf.InterlockedOr(20,(uint)round(v.a.x*255)+(uint)round(v.b.x*255)*256+(uint)round(v.c.x*255)*65536);
#endif
}
[numthreads(1,1,1)]
void cs() {
    outBuf.Store4(4,uint4(3,2,1,0));
    outBuf.Store4(20,uint4(3,2,1,1));
    outBuf.Store(36,0);
    outBuf.Store4(40,uint4(0,2,1,0));
}
)";
int main(){
    for(const char *s:{"vs","hs","ds","gs","ps","cs"
#ifdef PREFLIGHT
        ,"hs2"
#endif
    }){
        char target[16];sprintf_s(target,"%.2s_5_0",s);
        ComPtr<ID3DBlob> data,err;
        const D3D_SHADER_MACRO macros[]={
#ifdef WIDE
            {"WIDE","1"},
#endif
#ifdef RETURNS
            {"RETURNS","1"},
#ifdef STEPS
            {"STEPS","1"},
#endif
#endif
#ifdef MANY
            #define STR2(x) #x
#define STR(x) STR2(x)
            {"MANY",STR(MANY)},
#endif
#ifdef PREFLIGHT
            {"PREFLIGHT","1"},
#ifdef DYNAMIC
            {"DYNAMIC","1"},
#endif
#ifdef TRIPLE
            {"FACTOR","3.0"},
#else
            {"FACTOR","2.0"},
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
#if defined(STEPS)
#include <shader706.h>
#elif MANY == 28
#include <shader705.h>
#elif defined(MANY)
#include <shader704.h>
#elif defined(DYNAMIC)
#include <shader709.h>
#elif defined(TRIPLE)
#include <shader708.h>
#elif defined(PREFLIGHT)
#include <shader703.h>
#elif defined(WIDE)
#include <shader701.h>
#elif defined(RETURNS)
#include <shader702.h>
#else
#include <shader700.h>
#endif
#ifdef PREFLIGHT
static bool expectReject;
#endif
static unsigned checks, failures, blocked;
static void check(bool ok,const char *name,unsigned id) {
    checks++;
    if(!ok){ failures++; printf("FAIL700 test=%s id=%u\n",name,id); }
}
#define TRY(x) do {HRESULT hr_=(x); if(FAILED(hr_)){ failures++;printf("FAIL700 line=%d hr=%08lx\n",__LINE__,hr_);return;}}while(0)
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
        printf("QA700 stage=%s hr=%08lx\n",names[i],h[i]);
        check(SUCCEEDED(h[i]),"create_shader",i);
        if(FAILED(h[i])) ready=false;
    }
    if(!ready) {blocked++; return;}
#ifdef PREFLIGHT
    ComPtr<ID3D11HullShader> hs2;
    TRY(d->CreateHullShader(code_hs2,sizeof(code_hs2),nullptr,&hs2));
#endif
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
#ifdef MANY
    constexpr UINT extra=MANY;
#else
    constexpr UINT extra=0;
#endif
    D3D11_INPUT_ELEMENT_DESC desc[2+extra]={
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,8,D3D11_INPUT_PER_VERTEX_DATA,0}};
    ComPtr<ID3D11InputLayout> layout;
#ifdef MANY
    for(UINT k=0;k<extra;k++) desc[k+2]={"TEXCOORD",k,DXGI_FORMAT_R32G32B32A32_UINT,
        1,k*16,D3D11_INPUT_PER_INSTANCE_DATA,1};
#endif
    TRY(d->CreateInputLayout(desc,2+extra,code_vs,sizeof(code_vs),&layout));
    c->IASetInputLayout(layout.Get());
    struct V {float x,y;UINT color;};
    const V verts[]={{0,0,0},{-1,-1,0x11223344},{-1,3,0x11223344},{3,-1,0x11223344}};
    const UINT indices[]={99,0,1,2};
    ComPtr<ID3D11Buffer> vb,ib,args;
    bd={sizeof(verts),D3D11_USAGE_IMMUTABLE,D3D11_BIND_VERTEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={verts,0,0};
    TRY(d->CreateBuffer(&bd,&init,&vb));
    bd.ByteWidth=sizeof(indices);bd.BindFlags=D3D11_BIND_INDEX_BUFFER;init.pSysMem=indices;
    TRY(d->CreateBuffer(&bd,&init,&ib));
    UINT stride=sizeof(V),off=0;
    c->IASetVertexBuffers(0,1,vb.GetAddressOf(),&stride,&off);
#ifdef MANY
    UINT values[2][extra][4]={};
    for(UINT j=0;j<2;j++)for(UINT k=0;k<extra;k++)values[j][k][k%4]=j+1;
    bd.ByteWidth=sizeof(values);bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;init.pSysMem=values;
    ComPtr<ID3D11Buffer> more;
    TRY(d->CreateBuffer(&bd,&init,&more));
    stride=sizeof(values[0]);c->IASetVertexBuffers(1,1,more.GetAddressOf(),&stride,&off);
#endif
    c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    bd={64,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,
        D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS|D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&args));
    ComPtr<ID3D11UnorderedAccessView> av;
    ud.Buffer.NumElements=16;
    TRY(d->CreateUnorderedAccessView(args.Get(),&ud,&av));
#ifdef DYNAMIC
    ComPtr<ID3D11Buffer> params;
    bd={32,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&params));
    c->HSSetConstantBuffers(0,1,params.GetAddressOf());
#endif
    UINT zero[4]={};
    ID3D11UnorderedAccessView *none=nullptr;
#ifdef RETURNS
    const UINT passes=7;
#else
    const UINT passes=6;
#endif
    for(UINT pass=0;pass<passes;pass++){
        c->ClearUnorderedAccessViewUint(u.Get(),zero);
#ifdef RETURNS
        const UINT seed[]={0,0xfffffffeu,16,2,0,0,0,0x10000};
        if(pass>=3) c->UpdateSubresource(b.Get(),0,nullptr,seed,0,0);
#endif
        c->CSSetShader(cs.Get(),nullptr,0);
        c->CSSetUnorderedAccessViews(63,1,av.GetAddressOf(),nullptr);
        c->Dispatch(1,1,1);
        c->CSSetUnorderedAccessViews(63,1,&none,nullptr);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,u.GetAddressOf(),nullptr);
#ifdef PREFLIGHT
#ifdef DYNAMIC
        const float factor=pass==3?3.f:2.f;
        const float fs[]={factor,factor,factor,factor,factor,factor,factor,factor};
        c->UpdateSubresource(params.Get(),0,nullptr,fs,0,0);
#endif
        c->HSSetShader(pass==1||pass==3 ? hs2.Get():hs.Get(),nullptr,0);
#endif
        switch(pass){
        case 6:c->DrawInstanced(3,12,1,0);break;
        case 0:c->DrawInstanced(3,2,1,0);break;
        case 1:c->DrawIndexedInstanced(3,2,1,1,0);break;
        case 2:c->DrawInstancedIndirect(args.Get(),4);break;
        case 3:case 5:c->DrawIndexedInstancedIndirect(args.Get(),20);break;
        case 4:c->DrawInstancedIndirect(args.Get(),40);break;
        }
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,&none,nullptr);
        c->CopyResource(staging.Get(),b.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
#ifdef MANY
        const UINT expected[]={119,12,1,1,15,0x03221144,6,63};
#elif defined(WIDE)
        const UINT expected[]={119,12,1,1,15,0x44112233,6,63};
#elif defined(RETURNS)
        UINT expected[]={119,6,6,2,15,0x221144,6,0xfffff};
        if(pass==6){
            expected[0]=0x77777777; expected[1]=expected[2]=36; expected[3]=12;
            expected[6]=36; expected[7]=~0u;
        }
        if(pass==4) for(UINT i=0;i<8;i++)expected[i]=seed[i];
        else {
#ifdef STEPS
            const UINT step[]={0,2,3,5},bias[]={0,0,12,18};
#else
            const UINT step[]={0,1,1,1},bias[]={0,6,12,18};
#endif
            expected[7]=(pass>=3?seed[7]:0u)|(pass==6?~0u:63u);
            for(UINT stage=1;stage<=3;stage++){
                UINT start=pass>=3?seed[stage]:0u;
                for(UINT j=0;j<expected[stage];j++)
                    expected[7]|=1u<<((start+bias[stage]+j*step[stage])&31u);
                expected[stage]=start+step[stage]*expected[stage];
            }
        }
#else
        const UINT expected[]={119,12,1,1,15,0x221144,6,63};
#endif
        const UINT *v=(UINT*)m.pData;
        printf("QA700 pass=%u vs=%u hs=%u ds=%u gs=%u mask=%u color=%x count=%u tickets=%u\n",pass,v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7]);
        for(UINT i=0;i<8;i++){
            UINT want=expected[i];
#ifndef RETURNS
            if(pass==4) want=0;
#endif
#ifdef PREFLIGHT
            // Negative QA on a backend without non-unit tessellation replay.
            if(pass==1||pass==3){
                if(expectReject) want=pass==1 ? 0u : seed[i];
                else if(i==2||i==3) {
#ifdef TRIPLE
                    want=(i==2?78u:26u)+(pass==3?seed[i]:0);
#else
                    want=(i==2?36u:12u)+(pass==3?seed[i]:0);
#ifdef DYNAMIC
                    if(pass==3)want=(i==2?78u:26u)+seed[i];
#endif
#endif
                }
                else if(i==7) want=~0u;
            }
#endif
            check(v[i]==want,"readback",pass*8+i);
        }
        c->Unmap(staging.Get(),0);
    }
}
#ifdef PREFLIGHT
int main(int argc,char **argv){
    expectReject=argc==2 && !strcmp(argv[1],"--expect-reject");
    if(argc!=1 && !expectReject)return 2;
    printf("QA703 mode=%s\n",expectReject?"reject":"render");
#else
int main(){
#endif
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;
    if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c)))return 2;
    ComPtr<ID3D11Device1> dev;ComPtr<ID3D11DeviceContext1> ctx;
    if(FAILED(d.As(&dev))||FAILED(c.As(&ctx)))return 2;
    pipeline(dev.Get(),ctx.Get(),false);
    printf("QA700 level=%x checks=%u failures=%u blocked=%u\n",level,checks,failures,blocked);
    return failures||blocked?1:0;
}
#endif
