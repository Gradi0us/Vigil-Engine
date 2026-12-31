// Build and run /DGENERATE722 with d3dcompiler.lib > shader722.h,
// then rebuild without the define against d3d11.lib and /I<shader directory>.
// Identical DXBC is used on the Windows reference and the Android runtime.
#include <windows.h>
#include <wrl/client.h>
#include <stdio.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE722
#include <d3dcompiler.h>
static const char src[]=R"(
RWByteAddressBuffer result:register(u3);
cbuffer Transform:register(b7){float4 offset;}
struct V{float4 pos:SV_Position;};
V vs(uint id:SV_VertexID) {
    V v;v.pos=float4((id&1)?1:-1,(id&2)?1:-1,0,1);return v;
}
struct Q{float e[4]:SV_TessFactor;float f[2]:SV_InsideTessFactor;};
Q patch(InputPatch<V,4> p,uint id:SV_PrimitiveID){
    Q q;
    q.e[0]=q.e[1]=q.e[2]=q.e[3]=1;q.f[0]=q.f[1]=1;
    return q;
}
[domain("quad")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(4)][patchconstantfunc("patch")]
V hs(InputPatch<V,4> p,uint i:SV_OutputControlPointID){
#ifdef XOR
    result.InterlockedXor(4,0x7fff);
#else
    result.InterlockedMax(4,0x80000005u);
#endif
    return p[i];
}
[domain("quad")]
V ds(Q q,float2 uv:SV_DomainLocation,const OutputPatch<V,4> p){
    result.InterlockedOr(8,0x80);
    V v;
    v.pos=lerp(lerp(p[0].pos,p[1].pos,uv.x),lerp(p[2].pos,p[3].pos,uv.x),uv.y)+offset;
    return v;
}
[maxvertexcount(3)]
void gs(triangle V v[3],inout TriangleStream<V> s){
    result.InterlockedOr(12,0x100);
    V o;
    [unroll]for(uint i=0;i<3;i++){o.pos=v[i].pos+offset;s.Append(o);}
}
void ps(float4 p:SV_Position){result.InterlockedOr(16,1u<<((uint)p.x+4*(uint)p.y));}
)";
int main(){
    struct Compile{const char *id,*entry,*target,*flag;};
    const Compile jobs[]={{"vs","vs","vs_5_0","NONE"},{"hs_max","hs","hs_5_0","NONE"},
        {"hs_xor","hs","hs_5_0","XOR"},{"code_ds","ds","ds_5_0","NONE"},
        {"code_gs","gs","gs_5_0","NONE"},{"ps","ps","ps_5_0","NONE"}};
    for(auto &job:jobs){
        D3D_SHADER_MACRO m[]={{job.flag,"1"},{nullptr,nullptr}};
        ComPtr<ID3DBlob> data,error,dis;
        if(FAILED(D3DCompile(src,sizeof(src)-1,nullptr,m,nullptr,job.entry,job.target,
                            D3DCOMPILE_ENABLE_STRICTNESS,0,&data,&error))){
            if(error)fprintf(stderr,"%s",(char*)error->GetBufferPointer());
            return 2;
        }
        auto *bytes=(BYTE*)data->GetBufferPointer();
        size_t n=data->GetBufferSize();
        printf("static const unsigned char %s[]={\n",job.id);
        for(size_t i=0;i<n;i++)printf("%u,%s",bytes[i],i%32==31?"\n":"");
        puts("};");
        if(SUCCEEDED(D3DDisassemble(bytes,n,0,nullptr,&dis))){
            FILE *f;char file[64];sprintf_s(file,"%s.asm",job.id);
            if(!fopen_s(&f,file,"w")){fputs((char*)dis->GetBufferPointer(),f);fclose(f);}
        }
    }
    return 0;
}
#else
#include <d3d11.h>
#include <shader722.h>
#define TRY(expr) do {HRESULT hr_=(expr); if(FAILED(hr_)){printf("FAIL722 line=%d hr=%08lx\n",__LINE__,hr_);return 2;}}while(0)
int main(int argc,char **argv){
    // The default run is strictly FL11_1. A separate probe is for backend development.
    const bool probe=argc==2 && !strcmp(argv[1],"--probe");
    if(argc>1 && !probe)return 2;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},fl;
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,probe?2:1,D3D11_SDK_VERSION,&d,&fl,&c);
    if(FAILED(hr) || (!probe && fl!=D3D_FEATURE_LEVEL_11_1)){
        printf("QA722 level=%x checks=0 failures=0 blocked=1 hr=%08lx probe=%u\n",FAILED(hr)?0u:(UINT)fl,hr,(UINT)probe);
        return 4;
    }
    ComPtr<ID3D11VertexShader> vert;
    ComPtr<ID3D11HullShader> hull[2];
    ComPtr<ID3D11DomainShader> domain;
    ComPtr<ID3D11GeometryShader> geometry;
    ComPtr<ID3D11PixelShader> pixel;
    TRY(d->CreateVertexShader(vs,sizeof vs,nullptr,&vert));
    TRY(d->CreateHullShader(hs_max,sizeof hs_max,nullptr,&hull[0]));
    TRY(d->CreateHullShader(hs_xor,sizeof hs_xor,nullptr,&hull[1]));
    TRY(d->CreateDomainShader(code_ds,sizeof code_ds,nullptr,&domain));
    TRY(d->CreateGeometryShader(code_gs,sizeof code_gs,nullptr,&geometry));
    TRY(d->CreatePixelShader(ps,sizeof ps,nullptr,&pixel));
    ComPtr<ID3D11Buffer> result,staging,cb[2];
    D3D11_BUFFER_DESC bd={24,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&result));
    bd={24,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&staging));
    bd={16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    for(auto &b:cb) TRY(d->CreateBuffer(&bd,nullptr,&b));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=6;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u;
    TRY(d->CreateUnorderedAccessView(result.Get(),&ud,&u));
    D3D11_RASTERIZER_DESC rd={};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;TRY(d->CreateRasterizerState(&rd,&rs));
    D3D11_VIEWPORT vp={0,0,4,4,0,1};
    c->RSSetState(rs.Get());c->RSSetViewports(1,&vp);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST);
    c->VSSetShader(vert.Get(),nullptr,0);c->PSSetShader(pixel.Get(),nullptr,0);
    c->DSSetShader(domain.Get(),nullptr,0);
    c->GSSetShader(geometry.Get(),nullptr,0);
    c->DSSetConstantBuffers(7,1,cb[0].GetAddressOf());
    c->GSSetConstantBuffers(7,1,cb[1].GetAddressOf());
    // DS and GS both read b7, from distinct stages. Check every pixel,
    // including clipped triangles, and all UAV words including guards.
    UINT checks=0,failures=0;
    struct Case{float ds,gs; UINT pixels;};
    const Case tests[]={{0,0,0xffff},{1,0,0xcccc},{0,-1,0x3333},{1,-1,0xffff},{1,1,0}};
    UINT pass=0;
    for(auto &t:tests) for(UINT h=0;h<2;h++) for(UINT inst=0;inst<3;inst++,pass++){
        float offsets[2][4]={{t.ds,0,0,0},{t.gs,0,0,0}};
        for(UINT i=0;i<2;i++)c->UpdateSubresource(cb[i].Get(),0,nullptr,offsets[i],0,0);
        const UINT seed[]={0xaa55aa55,7,1,2,0,0x55aa55aa};
        c->UpdateSubresource(result.Get(),0,nullptr,seed,0,0);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,3,1,u.GetAddressOf(),nullptr);
        c->HSSetShader(hull[h].Get(),nullptr,0);
        c->DrawInstanced(4,inst,0,0);
        ID3D11UnorderedAccessView *none=nullptr;
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,3,1,&none,nullptr);
        c->CopyResource(staging.Get(),result.Get());
        D3D11_MAPPED_SUBRESOURCE m={};TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        auto v=(const UINT*)m.pData;
        UINT expected[]={seed[0],inst&&!h?0x80000005u:seed[1],inst?129u:1u,inst?258u:2u,inst?t.pixels:0u,seed[5]};
        for(UINT i=0;i<6;i++){
            checks++;if(v[i]!=expected[i]){failures++;printf("FAIL722 pass=%u word=%u got=%x want=%x\n",pass,i,v[i],expected[i]);}
        }
        c->Unmap(staging.Get(),0);
    }
    printf("QA722 level=%x checks=%u failures=%u blocked=0 probe=%u\n",fl,checks,failures,(UINT)probe);
    return failures?1:0;
}
#endif
