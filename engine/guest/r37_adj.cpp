// Vary the VS path and the GS reduction independently. The default test
// requires actual 11_1 creation. --fl110 is a separate replay control.
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef R37_ADJ_GENERATE
#include <d3dcompiler.h>
static const char src[]=R"(
RWByteAddressBuffer vsOut:register(u2);
RWByteAddressBuffer gsOut:register(u63);
struct V { float4 p:SV_Position; };
V normal(uint i:SV_VertexID) {
    V v; v.p=float4((i%3)==2?3:-1,(i%3)==1?3:-1,0,1);
    return v;
}
V writer(uint i:SV_VertexID,uint inst:SV_InstanceID) {
    vsOut.InterlockedOr(4,i==0xffffffffu||i==65535u?0x80000000u:(1u<<inst));
    return normal(i);
}
[maxvertexcount(3)]
void lines(lineadj V v[4], inout TriangleStream<V> s){
    gsOut.InterlockedAdd(4,7);
    s.Append(v[0]);s.Append(v[1]);s.Append(v[2]);
}
[maxvertexcount(3)]
void tris(triangleadj V v[6], inout TriangleStream<V> s){
    gsOut.InterlockedAdd(4,11);
    s.Append(v[0]);s.Append(v[1]);s.Append(v[2]);
}
uint color():SV_Target {return 0x3741;}
)";
int main() {
    const char *entries[]={"normal","writer","lines","tris","color"};
    for(unsigned j=0;j<_countof(entries);++j) {
        ComPtr<ID3DBlob> code,err;
        if(FAILED(D3DCompile(src,sizeof(src)-1,nullptr,nullptr,nullptr,entries[j],
            j<2?"vs_5_0":j==4?"ps_5_0":"gs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&err))) {
            if(err)fprintf(stderr,"%s\n",(const char*)err->GetBufferPointer());
            return 1;
        }
        printf("static const BYTE bc_%s[]={\n",entries[j]);
        for(size_t i=0;i<code->GetBufferSize();++i)
            printf("%u,%s",((BYTE*)code->GetBufferPointer())[i],i%32==31?"\n":"");
        puts("};");
    }
    return 0;
}
#else
#include <d3d11.h>
#include "r37_adj.h"
#define OK(expr) do { HRESULT hr_=(expr); if(FAILED(hr_)){printf("R37_ADJ FAIL line=%d hr=%08lx\n",__LINE__,hr_);return 2;} }while(0)
int main(int argc,char **argv) {
    bool control=argc==2 && !strcmp(argv[1],"--fl110");
    if(argc!=1 && !control)return 3;
    D3D_FEATURE_LEVEL req=control?D3D_FEATURE_LEVEL_11_0:D3D_FEATURE_LEVEL_11_1,fl={};
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&req,1,D3D11_SDK_VERSION,&d,&fl,&c);
    printf("R37_ADJ request=%x selected=%x hr=%08lx\n",req,fl,hr);
    if(FAILED(hr))return 4;
    if(req!=fl || fl!=d->GetFeatureLevel())return 1;
    ComPtr<ID3D11VertexShader> vs[2];
    ComPtr<ID3D11GeometryShader> gs[2];
    ComPtr<ID3D11PixelShader> ps;
    OK(d->CreateVertexShader(bc_normal,sizeof bc_normal,nullptr,&vs[0]));
    OK(d->CreateVertexShader(bc_writer,sizeof bc_writer,nullptr,&vs[1]));
    OK(d->CreateGeometryShader(bc_lines,sizeof bc_lines,nullptr,&gs[0]));
    OK(d->CreateGeometryShader(bc_tris,sizeof bc_tris,nullptr,&gs[1]));
    OK(d->CreatePixelShader(bc_color,sizeof bc_color,nullptr,&ps));
    c->PSSetShader(ps.Get(),nullptr,0);
    D3D11_RASTERIZER_DESC rd={};
    rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;
    OK(d->CreateRasterizerState(&rd,&rs));
    D3D11_VIEWPORT vp={0,0,2,2,0,1};
    c->RSSetState(rs.Get()); c->RSSetViewports(1,&vp);
    ComPtr<ID3D11Texture2D> target,pixels;
    ComPtr<ID3D11RenderTargetView> rtv;
    D3D11_TEXTURE2D_DESC td={2,2,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    OK(d->CreateTexture2D(&td,nullptr,&target));
    OK(d->CreateRenderTargetView(target.Get(),nullptr,&rtv));
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    OK(d->CreateTexture2D(&td,nullptr,&pixels));
    ComPtr<ID3D11Buffer> b[2],read,args,ib[2];
    ComPtr<ID3D11UnorderedAccessView> out[2];
    D3D11_BUFFER_DESC bd={32,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.FirstElement=4;ud.Buffer.NumElements=4;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    for(unsigned j=0;j<2;j++) {
        OK(d->CreateBuffer(&bd,nullptr,&b[j]));
        OK(d->CreateUnorderedAccessView(b[j].Get(),&ud,&out[j]));
    }
    bd={32,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    OK(d->CreateBuffer(&bd,nullptr,&read));
    bd={24,D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    OK(d->CreateBuffer(&bd,nullptr,&args));
    unsigned checks=0, failures=0;
    const D3D11_PRIMITIVE_TOPOLOGY topologies[]={D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ,
        D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ,D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ,
        D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ};
    for(unsigned shape=0;shape<4;shape++) {
        bool tri=shape>=2,strip=(shape&1)!=0;
        c->IASetPrimitiveTopology(topologies[shape]);c->GSSetShader(gs[tri].Get(),nullptr,0);
        unsigned all[1024]={999,998},length=0,primitives=0;
        unsigned arity=tri?6:4;
        const unsigned runs[]={9,0,1,6,7,8,3,4,69,128,209};
        for(unsigned j=0;j<_countof(runs);++j){
            unsigned n=strip?runs[j]:arity*3;
            if(j)all[2+length++]=UINT_MAX;
            for(unsigned i=0;i<n;++i)all[2+length++]=i;
            if(n>=arity)primitives+=strip?1+(n-arity)/(tri?2:1):n/arity;
            if(!strip)break;
        }
        uint16_t narrow[_countof(all)]={};
        for(unsigned i=0;i<length+2;++i)narrow[i]=uint16_t(all[i]);
        for(unsigned j=0;j<2;j++) {
            bd={UINT(j?sizeof all:sizeof narrow),D3D11_USAGE_IMMUTABLE,D3D11_BIND_INDEX_BUFFER,0,0};
            D3D11_SUBRESOURCE_DATA data={j?(const void*)all:(const void*)narrow,0,0};
            ib[j].Reset();OK(d->CreateBuffer(&bd,&data,&ib[j]));
        }
        for(unsigned replay=0;replay<2;replay++)for(unsigned pass=0;pass<7;pass++){
            c->VSSetShader(vs[replay].Get(),nullptr,0);
            unsigned inst=pass==6?0:2;
            unsigned n=pass<2?arity*3:length;
            unsigned count=pass<2?(strip?1+(n-arity)/(tri?2:1):3):primitives;
            const UINT seed[]={1,2,3,4,0x11223344,0,0x40000000,0x55667788};
            const float black[4]={};
            c->ClearRenderTargetView(rtv.Get(),black);
            for(auto &dst:b)c->UpdateSubresource(dst.Get(),0,nullptr,seed,0,0);
            ID3D11UnorderedAccessView *slots[62]={};
            slots[0]=out[0].Get();slots[61]=out[1].Get();
            c->OMSetRenderTargetsAndUnorderedAccessViews(1,rtv.GetAddressOf(),nullptr,2,62,slots,nullptr);
            unsigned wide=pass>=4;
            c->IASetIndexBuffer(ib[wide].Get(),wide?DXGI_FORMAT_R32_UINT:DXGI_FORMAT_R16_UINT,wide?4:2);
            if(pass==0)c->DrawInstanced(n,inst,0,0);
            else if(pass==2||pass==4)c->DrawIndexedInstanced(n,inst,1,0,0);
            else{
                const UINT cmd[]={99,n,inst,pass==1?0u:1u,0,0};
                c->UpdateSubresource(args.Get(),0,nullptr,cmd,0,0);
                if(pass==1)c->DrawInstancedIndirect(args.Get(),4);
                else c->DrawIndexedInstancedIndirect(args.Get(),4);
            }
            slots[0]=slots[61]=nullptr;
            c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,2,62,slots,nullptr);
            auto check=[&](UINT id,UINT got,UINT expect) {
                ++checks;
                if(got!=expect && ++failures<=20)
                    printf("R37_ADJ FAIL shape=%u replay=%u pass=%u id=%u got=%08x expect=%08x\n",
                           shape,replay,pass,id,got,expect);
            };
            D3D11_MAPPED_SUBRESOURCE m={};
            for(unsigned j=0;j<2;++j) {
                c->CopyResource(read.Get(),b[j].Get());
                OK(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
                unsigned result=j?count*inst*(tri?11:7):replay*((1u<<inst)-1u);
                for(unsigned i=0;i<8;i++)check(8*j+i,((UINT*)m.pData)[i],i==5?result:seed[i]);
                c->Unmap(read.Get(),0);
            }
            c->CopyResource(pixels.Get(),target.Get());
            OK(c->Map(pixels.Get(),0,D3D11_MAP_READ,0,&m));
            for(unsigned i=0;i<4;i++)
                check(16+i,((UINT*)((BYTE*)m.pData+(i/2)*m.RowPitch))[i%2],inst?0x3741:0);
            c->Unmap(pixels.Get(),0);
        }
    }
    printf("R37_ADJ level=%x checks=%u failures=%u control=%u\n",fl,checks,failures,control);
    return failures?1:0;
}
#endif
