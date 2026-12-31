// Tạo DXBC trên Windows, chạy cùng bytecode cho cả hai nền tảng.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE717
#include <d3dcompiler.h>
static bool shader(const char *name, const char *target, const char *source) {
    ComPtr<ID3DBlob> blob, error;
    if (FAILED(D3DCompile(source,strlen(source),nullptr,nullptr,nullptr,"main",target,
                         D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&error))) {
        if (error) fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    for (size_t i=0;i<blob->GetBufferSize();++i)
        printf("%u,%s",((BYTE*)blob->GetBufferPointer())[i],i%32==31?"\n":"");
    puts("};");
    return true;
}
#define VARYINGS "struct V { float4 a[8]:TEXCOORD0; nointerpolation uint id:MARK; nointerpolation int neg:NEG; float4 p:SV_Position; float clip:SV_ClipDistance0; float cull:SV_CullDistance0; };"
int main() {
    return !(shader("writer","vs_5_0", VARYINGS R"(
        RWByteAddressBuffer dst:register(u1);
        V main(uint i:SV_VertexID, uint j:SV_InstanceID) {
            V v;
            uint old;
            dst.InterlockedAdd(4*(4+4*j+i),1,old);
            [unroll] for (uint k=0;k<8;k++) v.a[k]=float4(k+1,k+2,k+3,k+4);
            v.id=0x1afed000u+j+old;
            v.neg=-7;
            v.p=float4(i==2?3:-1,i==1?3:-1,0,1);
            v.clip=j==1?-1:1;
            v.cull=j==2?-1:1;
            return v;
        })") &&
        shader("pixel","ps_5_0", VARYINGS R"(
        uint main(V v):SV_Target {
            float4 acc=0;
            [unroll] for (uint k=0;k<8;k++) acc+=v.a[k];
            return v.id+v.neg+uint(dot(acc,1.0.xxxx)+0.5);
        })"));
}
#else
#include <d3d11.h>
#include <shader717.h>
#define TRY(x) do { HRESULT hr=(x); if(FAILED(hr)){printf("FAIL717 line=%d hr=%08lx\n",__LINE__,hr);return 2;} } while(0)
int main() {
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c));
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(d->CreateVertexShader(writer,sizeof writer,nullptr,&vs));
    TRY(d->CreatePixelShader(pixel,sizeof pixel,nullptr,&ps));
    c->VSSetShader(vs.Get(),nullptr,0);
    c->PSSetShader(ps.Get(),nullptr,0);
    D3D11_RASTERIZER_DESC rd={};
    rd.CullMode=D3D11_CULL_NONE;
    rd.FillMode=D3D11_FILL_SOLID;
    rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;
    TRY(d->CreateRasterizerState(&rd,&rs));
    c->RSSetState(rs.Get());
    D3D11_VIEWPORT vp={0,0,4,4,0,1};
    c->RSSetViewports(1,&vp);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ComPtr<ID3D11Texture2D> rt,read;
    D3D11_TEXTURE2D_DESC td={4,4,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(d->CreateTexture2D(&td,nullptr,&rt));
    ComPtr<ID3D11RenderTargetView> rtv;
    TRY(d->CreateRenderTargetView(rt.Get(),nullptr,&rtv));
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(d->CreateTexture2D(&td,nullptr,&read));
    ComPtr<ID3D11Buffer> dst,rb,ib,args,copy;
    D3D11_BUFFER_DESC bd={80,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&dst));
    bd={80,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&rb));
    const WORD indices[]={42,2,0,1};
    D3D11_SUBRESOURCE_DATA src={indices,0,0};
    bd={sizeof indices,D3D11_USAGE_DEFAULT,D3D11_BIND_INDEX_BUFFER,0,0,0};
    TRY(d->CreateBuffer(&bd,&src,&ib));
    c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);
    const UINT commands[]={42,3,3,0,0,3,3,1,0,0};
    src.pSysMem=commands;
    bd={sizeof commands,D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    TRY(d->CreateBuffer(&bd,&src,&copy));
    TRY(d->CreateBuffer(&bd,nullptr,&args));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=20;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u;
    TRY(d->CreateUnorderedAccessView(dst.Get(),&ud,&u));
    UINT zero[4]={},checks=0,failures=0;
    float clear[4]={};
    for (UINT t=0;t<4;t++) {
        c->ClearRenderTargetView(rtv.Get(),clear);
        c->ClearUnorderedAccessViewUint(u.Get(),zero);
        c->OMSetRenderTargetsAndUnorderedAccessViews(1,rtv.GetAddressOf(),nullptr,1,1,u.GetAddressOf(),nullptr);
        c->CopyResource(args.Get(),copy.Get());
        if(t==0)c->DrawInstanced(3,3,0,0);
        if(t==1)c->DrawIndexedInstanced(3,3,1,0,0);
        if(t==2)c->DrawInstancedIndirect(args.Get(),4);
        if(t==3)c->DrawIndexedInstancedIndirect(args.Get(),20);
        ID3D11UnorderedAccessView *none=nullptr;
        c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
        c->CopyResource(rb.Get(),dst.Get());
        c->CopyResource(read.Get(),rt.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(c->Map(rb.Get(),0,D3D11_MAP_READ,0,&m));
        const UINT *p=(UINT*)m.pData;
        for(UINT i=0;i<20;i++){checks++;failures+=(p[i]!=UINT(i>=4&&i<16&&i%4<3));}
        printf("QA717 draw=%u counters=%u,%u,%u ",t,p[4],p[8],p[12]);
        c->Unmap(rb.Get(),0);
        TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        printf("pixel=%08x\n",*(const UINT*)m.pData);
        for(UINT y=0;y<4;y++)for(UINT x=0;x<4;x++){
            checks++;
            failures+=(((const UINT*)m.pData)[y*(m.RowPitch/4)+x]!=(0x1afed000u-7u+192u));
        }
        c->Unmap(read.Get(),0);
    }
    printf("QA717 level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
#endif