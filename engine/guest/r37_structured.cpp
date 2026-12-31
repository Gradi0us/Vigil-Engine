// Compile the HLSL once on Windows. The guest runs the same DXBC without D3DCompiler.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE_R37_STRUCTURED
#include <d3dcompiler.h>
static const char source[]=R"(
RWStructuredBuffer<uint4> data : register(u7);
struct V { float4 pos:SV_Position; };
struct Patch { float edge[3]:SV_TessFactor; float inside:SV_InsideTessFactor; };
V vs(uint i:SV_VertexID) {
    V v; v.pos=float4(i==2?3:-1,i==1?3:-1,0,1); return v;
}
Patch patch(InputPatch<V,3> input) {
    Patch p; p.edge[0]=p.edge[1]=p.edge[2]=p.inside=1; return p;
}
[domain("tri")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("patch")]
V hs(InputPatch<V,3> input,uint i:SV_OutputControlPointID) {
    InterlockedAdd(data[1].z,2u); return input[i];
}
[domain("tri")]
V ds(Patch p,float3 b:SV_DomainLocation,const OutputPatch<V,3> input) {
    V v; v.pos=input[0].pos*b.x+input[1].pos*b.y+input[2].pos*b.z;
    InterlockedOr(data[0].y,64u); return v;
}
[maxvertexcount(3)]
void gs(triangle V v[3],inout TriangleStream<V> s) {
    InterlockedAdd(data[2].w,3u);
    s.Append(v[0]);s.Append(v[1]);s.Append(v[2]);
}
[maxvertexcount(3)]
void ticket(triangle V v[3],inout TriangleStream<V> s) {
    uint old; InterlockedAdd(data[1].y,1u,old);
    InterlockedOr(data[3].w,1u<<old);
    s.Append(v[0]);s.Append(v[1]);s.Append(v[2]);
}
void ps(V v) { InterlockedOr(data[0].x,1u<<((uint)v.pos.x+2*(uint)v.pos.y)); }
)";
int main() {
    const char *names[]={"vs","hs","ds","gs","ticket","ps"};
    const char *profiles[]={"vs_5_0","hs_5_0","ds_5_0","gs_5_0","gs_5_0","ps_5_0"};
    for (int i=0;i<6;i++) {
        ComPtr<ID3DBlob> blob,error;
        if (FAILED(D3DCompile(source,sizeof(source)-1,nullptr,nullptr,nullptr,names[i],profiles[i],
                              D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error))) {
            if (error) fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());
            return 1;
        }
        printf("static const unsigned char code_%s[]={\n",names[i]);
        for (size_t j=0;j<blob->GetBufferSize();j++)
            printf("%u,%s",((BYTE*)blob->GetBufferPointer())[j],j%32==31?"\n":"");
        puts("};");
    }
    return 0;
}
#else
#include <d3d11.h>
#include <r37_structured.h>
#define TRY(x) do { HRESULT h=(x); if (FAILED(h)) {printf("R37_STRUCTURED line=%d hr=%08lx\n",__LINE__,h);return 2;} } while(0)
int main() {
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    const D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL level;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c));
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11HullShader> hs; ComPtr<ID3D11DomainShader> ds;
    ComPtr<ID3D11GeometryShader> gs,ticket;
    TRY(d->CreateVertexShader(code_vs,sizeof code_vs,nullptr,&vs));
    TRY(d->CreateHullShader(code_hs,sizeof code_hs,nullptr,&hs));
    TRY(d->CreateDomainShader(code_ds,sizeof code_ds,nullptr,&ds));
    TRY(d->CreateGeometryShader(code_gs,sizeof code_gs,nullptr,&gs));
    TRY(d->CreateGeometryShader(code_ticket,sizeof code_ticket,nullptr,&ticket));
    TRY(d->CreatePixelShader(code_ps,sizeof code_ps,nullptr,&ps));
    ComPtr<ID3D11Buffer> buf,read;
    D3D11_BUFFER_DESC b={96,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,16};
    TRY(d->CreateBuffer(&b,nullptr,&buf));
    b={96,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&b,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC uv={};
    uv.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;uv.Buffer.FirstElement=1;uv.Buffer.NumElements=4;
    ComPtr<ID3D11UnorderedAccessView> view;
    TRY(d->CreateUnorderedAccessView(buf.Get(),&uv,&view));
    D3D11_VIEWPORT vp={0,0,2,2,0,1}; c->RSSetViewports(1,&vp);
    D3D11_RASTERIZER_DESC rd={};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs; TRY(d->CreateRasterizerState(&rd,&rs));c->RSSetState(rs.Get());
    c->VSSetShader(vs.Get(),nullptr,0);c->PSSetShader(ps.Get(),nullptr,0);
    UINT failures=0,checks=0;
    for (UINT pass=0;pass<4;pass++) {
        const bool tess=(pass&1)!=0,chain=pass>=2;
        c->IASetPrimitiveTopology(tess?D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST:D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->HSSetShader(tess?hs.Get():nullptr,nullptr,0);
        c->DSSetShader(tess?ds.Get():nullptr,nullptr,0);
        c->GSSetShader(chain?ticket.Get():(tess?nullptr:gs.Get()),nullptr,0);
        UINT initial[24]={},expected[24];
        for (UINT j=0;j<24;j++) if(j<4 || j>=20) initial[j]=0xface0000u+j;
        memcpy(expected,initial,sizeof initial);
        const UINT count=3+pass;
        expected[4]=15;
        if(tess) {expected[5]=64;expected[10]=6*count;}
        if(chain) {expected[9]=count;expected[19]=(1u<<count)-1;}
        else if(!tess) expected[15]=3*count;
        c->UpdateSubresource(buf.Get(),0,nullptr,initial,0,0);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,7,1,view.GetAddressOf(),nullptr);
        c->DrawInstanced(3,count,0,0);
        ID3D11UnorderedAccessView *none=nullptr;
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,7,1,&none,nullptr);
        c->CopyResource(read.Get(),buf.Get());
        D3D11_MAPPED_SUBRESOURCE m={};TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        const UINT *v=(const UINT*)m.pData;
        for (UINT j=0;j<24;j++) {
            checks++;
            if(v[j]!=expected[j]) {
                printf("R37_STRUCTURED pass=%u word=%u got=%u expected=%u\n",pass,j,v[j],expected[j]);
                failures++;
            }
        }
        c->Unmap(read.Get(),0);
    }
    printf("R37_STRUCTURED level=%x checks=%u failures=%u\n",level,checks,failures);
    return failures?1:0;
}
#endif
