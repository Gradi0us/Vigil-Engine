// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE707
#include <d3dcompiler.h>
static bool shader(const char *name,const char *target,const char *src) {
    ComPtr<ID3DBlob> blob,error;
    const D3D_SHADER_MACRO macros[]={
#ifdef INSTANCES
        {"INSTANCES","1"},
#endif
        {nullptr,nullptr}};
    if(FAILED(D3DCompile(src,strlen(src),nullptr,macros,nullptr,"main",target,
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
    return !(shader("vs","vs_5_0",R"(
        RWByteAddressBuffer dst:register(u1);
        float4 main(uint i:SV_VertexID,uint j:SV_InstanceID):SV_Position {
#ifdef INSTANCES
            dst.Store(4*(16+j*3+i),1+j*3+i);
            return j==0?float4(i==2?3:-1,i==1?3:-1,0,1):float4(-3,-3,0,1);
#else
            dst.Store(4*(16+j*131073+i),i+1+j*131073);
            uint k=i%3;
            return i<3?float4(k==2?3:-1,k==1?3:-1,0,1):float4(-3,-3,0,1);
#endif
        })") &&
        shader("ps","ps_5_0",R"(
        RWByteAddressBuffer dst:register(u1);
        void main(float4 p:SV_Position) {
            dst.InterlockedOr(12,1u<<((uint)p.x+2*(uint)p.y));
        })") &&
        shader("cs","cs_5_0",R"(
        RWByteAddressBuffer args:register(u0);
        [numthreads(1,1,1)]void main(){
#ifdef INSTANCES
            args.Store4(0,uint4(3,65535,0,0));
            args.Store4(16,uint4(3,65536,0,0));
            args.Store4(32,uint4(3,65537,0,0));
            args.Store4(48,uint4(3,0,0,0));
#else
            args.Store4(0,uint4(65535,2,0,0));
            args.Store4(16,uint4(131073,2,0,0));
            args.Store4(32,uint4(65538,2,0,0));
            args.Store4(48,uint4(0,2,0,0));
#endif
        })"));
}
#else
#include <d3d11.h>
#ifdef INSTANCES
#include <shader710.h>
#else
#include <shader707.h>
#endif
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL707 line=%d hr=%08lx\n",__LINE__,h);return 2;}}while(0)
int main(){
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c));
    ComPtr<ID3D11VertexShader> v;ComPtr<ID3D11PixelShader> p;ComPtr<ID3D11ComputeShader> s;
    TRY(d->CreateVertexShader(vs,sizeof vs,nullptr,&v));
    TRY(d->CreatePixelShader(ps,sizeof ps,nullptr,&p));
    TRY(d->CreateComputeShader(cs,sizeof cs,nullptr,&s));
    ComPtr<ID3D11Buffer> b,args,read;
    constexpr UINT bytes=(16+2*131073)*4;
    D3D11_BUFFER_DESC bd={bytes,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&b));
    bd.ByteWidth=64;bd.MiscFlags|=D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
    TRY(d->CreateBuffer(&bd,nullptr,&args));
    bd={bytes,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=bytes/4;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u,a;
    TRY(d->CreateUnorderedAccessView(b.Get(),&ud,&u));
    ud.Buffer.NumElements=16;TRY(d->CreateUnorderedAccessView(args.Get(),&ud,&a));
    ID3D11UnorderedAccessView *none=nullptr;
    c->CSSetShader(s.Get(),nullptr,0);
    c->CSSetUnorderedAccessViews(0,1,a.GetAddressOf(),nullptr);
    c->Dispatch(1,1,1);c->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    D3D11_VIEWPORT vp={0,0,2,2,0,1};c->RSSetViewports(1,&vp);
    D3D11_RASTERIZER_DESC rd={};rd.CullMode=D3D11_CULL_NONE;rd.FillMode=D3D11_FILL_SOLID;rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;TRY(d->CreateRasterizerState(&rd,&rs));c->RSSetState(rs.Get());
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(v.Get(),nullptr,0);c->PSSetShader(p.Get(),nullptr,0);
#ifdef INSTANCES
    const UINT sizes[]={65535,65536,65537,0};
#else
    const UINT sizes[]={65535,131073,65538,0};
#endif
    UINT zero[4]={},fail=0;
    for(UINT t=0;t<8;t++){
        const UINT n=sizes[t%4];
        c->ClearUnorderedAccessViewUint(u.Get(),zero);
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,u.GetAddressOf(),nullptr);
        if(t>=4)c->DrawInstancedIndirect(args.Get(),16*(t%4));
#ifdef INSTANCES
        else c->DrawInstanced(3,n,0,0);
#else
        else c->DrawInstanced(n,2,0,0);
#endif
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
        c->CopyResource(read.Get(),b.Get());
        D3D11_MAPPED_SUBRESOURCE m={};TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        const UINT *x=(UINT*)m.pData;
        UINT bad[2]={};
        for(UINT j=0;j<2;j++)for(UINT i=0;i<131073;i++){
            UINT k=i+j*131073;
#ifdef INSTANCES
            if(x[16+k]!=(k<n*3?k+1:0))bad[j]++;
#else
            if(x[16+k]!=(i<n?k+1:0))bad[j]++;
#endif
        }
        printf("QA707 draw=%u n=%u bad0=%u bad1=%u guard=%u mask=%u\n",t,n,bad[0],bad[1],x[0],x[3]);
        fail+=(bad[0]!=0)+(bad[1]!=0)+(x[0]!=0)+(x[3]!=(n?15u:0u));
        c->Unmap(read.Get(),0);
    }
    printf("QA707 level=%x checks=32 failures=%u blocked=0\n",level,fail);
    return fail?1:0;
}
#endif
