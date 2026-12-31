// Build and run /DGENERATE718 with d3dcompiler.lib > shader718.h,
// then rebuild without the define against d3d11.lib and /I<shader directory>.
// Identical DXBC is used on the Windows reference and the Android runtime.
#include <windows.h>
#include <wrl/client.h>
#include <stdio.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE718
#include <d3dcompiler.h>
static const char src[]=R"(
RWByteAddressBuffer result:register(u3);
cbuffer Props:register(b1){ float4 factors[128]; }
struct V{float4 pos:SV_Position;};
V vs(uint id:SV_VertexID) {
    V v;v.pos=float4((id&1)?1:-1,(id&2)?1:-1,0,1);return v;
}
struct Q{float e[4]:SV_TessFactor;float f[2]:SV_InsideTessFactor;};
Q patch(InputPatch<V,4> p,uint id:SV_PrimitiveID){
    Q q;
#ifdef DYNAMIC
    q.e[0]=q.e[1]=factors[id].x;q.e[2]=q.e[3]=factors[id].y;
    q.f[0]=factors[id].z;q.f[1]=factors[id].w;
#else
    q.e[0]=q.e[2]=2;q.e[1]=q.e[3]=3;q.f[0]=3;q.f[1]=2;
#endif
    return q;
}
[domain("quad")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(4)][patchconstantfunc("patch")]
V hs(InputPatch<V,4> p,uint i:SV_OutputControlPointID){
    result.InterlockedAdd(4,2);
    return p[i];
}
[domain("quad")]
V ds(Q q,float2 uv:SV_DomainLocation,const OutputPatch<V,4> p){
#ifdef TICKET
    uint old;result.InterlockedAdd(8,1,old);
    result.InterlockedOr(12,1u<<old);
#else
    result.InterlockedAdd(8,3);
#endif
    V v;v.pos=lerp(lerp(p[0].pos,p[1].pos,uv.x),lerp(p[2].pos,p[3].pos,uv.x),uv.y);
    return v;
}
void ps(float4 p:SV_Position){result.InterlockedOr(16,1u<<((uint)p.x+4*(uint)p.y));}
)";
int main(){
    struct Compile{const char *id,*entry,*target,*flag;};
    const Compile jobs[]={{"vs","vs","vs_5_0","NONE"},{"hs_quad","hs","hs_5_0","NONE"},
        {"hs_dyn","hs","hs_5_0","DYNAMIC"},{"ds_quad","ds","ds_5_0","NONE"},
        {"ds_ticket","ds","ds_5_0","TICKET"},{"ps","ps","ps_5_0","NONE"}};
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
#include <shader718.h>
#define TRY(expr) do {HRESULT hr_=(expr); if(FAILED(hr_)){printf("FAIL718 line=%d hr=%08lx\n",__LINE__,hr_);return 2;}}while(0)
int main(){
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},fl;
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&fl,&c));
    ComPtr<ID3D11VertexShader> vert;
    ComPtr<ID3D11HullShader> hull[2];
    ComPtr<ID3D11DomainShader> domain[2];
    ComPtr<ID3D11PixelShader> pixel;
    TRY(d->CreateVertexShader(vs,sizeof vs,nullptr,&vert));
    TRY(d->CreateHullShader(hs_quad,sizeof hs_quad,nullptr,&hull[0]));
    TRY(d->CreateHullShader(hs_dyn,sizeof hs_dyn,nullptr,&hull[1]));
    TRY(d->CreateDomainShader(ds_quad,sizeof ds_quad,nullptr,&domain[0]));
    TRY(d->CreateDomainShader(ds_ticket,sizeof ds_ticket,nullptr,&domain[1]));
    TRY(d->CreatePixelShader(ps,sizeof ps,nullptr,&pixel));
    ComPtr<ID3D11Buffer> result,staging,cb;
    D3D11_BUFFER_DESC bd={24,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&result));
    bd={24,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&staging));
    bd={128*16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&cb));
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
    c->HSSetConstantBuffers(1,1,cb.GetAddressOf());
    UINT checks=0,failures=0;
    // No GS. Counts below are domain points, not triangle corners.
    struct Case{UINT dynamic,patches,inst,points;};
    const Case tests[]={{0,1,1,12},{1,1,2,0},{1,2,1,4},{1,4,2,16},{1,65,1,29},{0,3,2,36}};
    float factors[128][4]={{0,2,1,1},{1,1,1,1},{2,3,3,2},{2,0,4,4},{1.5f,1.75f,2,2}};
    for(float &f:factors[64]) f=1;
    c->UpdateSubresource(cb.Get(),0,nullptr,factors,0,0);
    UINT pass=0;
    for(auto &t:tests) for(UINT ticket=0;ticket<2;ticket++,pass++){
        const UINT seed[]={0xaa55aa55,7,0xfffffffeu,0,0,0x55aa55aa};
        c->UpdateSubresource(result.Get(),0,nullptr,seed,0,0);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,3,1,u.GetAddressOf(),nullptr);
        c->HSSetShader(hull[t.dynamic].Get(),nullptr,0);c->DSSetShader(domain[ticket].Get(),nullptr,0);
        c->DrawInstanced(4*t.patches,t.inst,0,0);
        c->OMSetRenderTargets(0,nullptr,nullptr);
        c->CopyResource(staging.Get(),result.Get());
        D3D11_MAPPED_SUBRESOURCE m={};TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        auto v=(const UINT*)m.pData;
        UINT visits=t.points*t.inst,mask=0;
        if(ticket)for(UINT i=0;i<visits&&i<32;++i)mask|=1u<<((seed[2]+i)&31);
        UINT expected[]={seed[0],seed[1]+8*t.patches*t.inst,seed[2]+(ticket?1:3)*visits,mask,visits?65535u:0u,seed[5]};
        printf("QA718 pass=%u hs=%u ds=%u tickets=%08x pixels=%04x\n",pass,v[1],v[2],v[3],v[4]);
        for(UINT i=0;i<6;i++){
            checks++;if(v[i]!=expected[i]){failures++;printf("FAIL718 pass=%u word=%u got=%u want=%u\n",pass,i,v[i],expected[i]);}
        }
        c->Unmap(staging.Get(),0);
    }
    printf("QA718 level=%x checks=%u failures=%u blocked=0\n",fl,checks,failures);
    return failures?1:0;
}
#endif
