// Build with /DGENERATE719 and d3dcompiler.lib first. Redirect stdout to
// shader719.h, then build without that define and link d3d11.lib.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE719
#include <d3dcompiler.h>
static const char src[]=R"(
RWByteAddressBuffer result:register(u63);
struct V {float4 p:SV_Position;};
V vs(uint i:SV_VertexID) {
    V v;
    v.p=float4((i%3)==2?3:-1,(i%3)==1?3:-1,0,1);
    return v;
}
uint ps():SV_Target {return 0x3579abdu;}
#define TRI s.Append(v[0]);s.Append(v[1]);s.Append(v[2]);
[instance(3)][maxvertexcount(3)]
void add3(triangle V v[3],inout TriangleStream<V> s) {
    result.InterlockedAdd(4,7); TRI
}
[instance(4)][maxvertexcount(3)]
void ids4(triangle V v[3],uint id:SV_GSInstanceID,inout TriangleStream<V> s) {
    result.InterlockedAdd(4,id);
    if(id==2){ TRI }
}
[instance(5)][maxvertexcount(3)]
void prim5(triangle V v[3],uint id:SV_PrimitiveID,inout TriangleStream<V> s) {
    result.InterlockedAdd(4,id); TRI
}
[instance(2)][maxvertexcount(3)]
void xor2(triangle V v[3],inout TriangleStream<V> s) {
    result.InterlockedXor(4,0xff); TRI
}
[instance(3)][maxvertexcount(3)]
void xor3(triangle V v[3],inout TriangleStream<V> s) {
    result.InterlockedXor(4,0xff); TRI
}
[instance(2)][maxvertexcount(3)]
void ticket2(triangle V v[3],inout TriangleStream<V> s) {
    uint old;
    result.InterlockedAdd(4,3,old);
    result.InterlockedOr(8,1u<<(old+2)); TRI
}
[instance(2)][maxvertexcount(3)]
void line2(lineadj V v[4],inout TriangleStream<V> s) {
    result.InterlockedAdd(4,11); TRI
}
[instance(3)][maxvertexcount(3)]
void adj3(triangleadj V v[6],inout TriangleStream<V> s) {
    result.InterlockedAdd(4,13); TRI
}
)";
int main(){
    const char *names[]={"vs","ps","add3","ids4","prim5","xor2","xor3","ticket2","line2","adj3"};
    for(unsigned k=0;k<_countof(names);++k){
        ComPtr<ID3DBlob> blob,err,dis;
        if(FAILED(D3DCompile(src,sizeof(src)-1,nullptr,nullptr,nullptr,names[k],
                k==0?"vs_5_0":k==1?"ps_5_0":"gs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&err))){
            if(err)fprintf(stderr,"%s\n",(char*)err->GetBufferPointer());
            return 1;
        }
        if(SUCCEEDED(D3DDisassemble(blob->GetBufferPointer(),blob->GetBufferSize(),0,nullptr,&dis)))
            fprintf(stderr,"%s\n",(char*)dis->GetBufferPointer());
        printf("static const unsigned char code_%s[]={\n",names[k]);
        for(size_t i=0;i<blob->GetBufferSize();++i)
            printf("%u,%s",((BYTE*)blob->GetBufferPointer())[i],i%32==31?"\n":"");
        puts("};");
    }
    return 0;
}
#else
#include <d3d11.h>
#include <shader719.h>
#define TRY(expr) do{HRESULT hr_=(expr);if(FAILED(hr_)){printf("FAIL719 line=%d hr=%08lx\n",__LINE__,hr_);return 2;}}while(0)
int main(){
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,
                          D3D11_SDK_VERSION,&d,&level,&c));
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(d->CreateVertexShader(code_vs,sizeof code_vs,nullptr,&vs));
    TRY(d->CreatePixelShader(code_ps,sizeof code_ps,nullptr,&ps));
    c->VSSetShader(vs.Get(),nullptr,0);
    c->PSSetShader(ps.Get(),nullptr,0);
    D3D11_RASTERIZER_DESC rd={};
    rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;
    TRY(d->CreateRasterizerState(&rd,&rs));
    D3D11_VIEWPORT vp={0,0,2,2,0,1};
    c->RSSetState(rs.Get());c->RSSetViewports(1,&vp);
    ComPtr<ID3D11Texture2D> rt,read;
    ComPtr<ID3D11RenderTargetView> view;
    D3D11_TEXTURE2D_DESC td={2,2,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(d->CreateTexture2D(&td,nullptr,&rt));
    TRY(d->CreateRenderTargetView(rt.Get(),nullptr,&view));
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(d->CreateTexture2D(&td,nullptr,&read));
    ComPtr<ID3D11Buffer> b,staging,ib,args;
    D3D11_BUFFER_DESC bd={32,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&b));
    bd.Usage=D3D11_USAGE_STAGING;bd.BindFlags=0;bd.MiscFlags=0;bd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(d->CreateBuffer(&bd,nullptr,&staging));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.FirstElement=4;ud.Buffer.NumElements=4;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> u;
    TRY(d->CreateUnorderedAccessView(b.Get(),&ud,&u));
    const UINT indices[]={99,0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0,1,2};
    bd={sizeof indices,D3D11_USAGE_IMMUTABLE,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={indices,0,0};
    TRY(d->CreateBuffer(&bd,&init,&ib));
    c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    bd={24,D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    TRY(d->CreateBuffer(&bd,nullptr,&args));
    struct Case {const char *name;const BYTE *code;size_t size;UINT arity,delta;};
    #define GS(name,a,d) {#name,code_##name,sizeof code_##name,a,d}
    const Case tests[]={GS(add3,3,21),GS(ids4,3,6),GS(prim5,3,15),GS(xor2,3,0),
                        GS(xor3,3,255),GS(ticket2,3,3),GS(line2,4,22),GS(adj3,6,39)};
    UINT checks=0,failures=0;
    for(UINT k=0;k<_countof(tests);++k){
        const Case &t=tests[k];
        ComPtr<ID3D11GeometryShader> gs;
        HRESULT hr=d->CreateGeometryShader(t.code,t.size,nullptr,&gs);
        printf("QA719 gs=%s hr=%08lx\n",t.name,hr);
        if(FAILED(hr)){++failures;continue;}
        c->IASetPrimitiveTopology(t.arity==4?D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ:
            t.arity==6?D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ:D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->GSSetShader(gs.Get(),nullptr,0);
        for(UINT pass=0;pass<4;++pass){
            const UINT inst=pass==3?0:pass+1, n=3*t.arity;
            const UINT seed[]={1,2,3,4,0x11223344,0xfffffffeu,0x40000000,0x55667788};
            UINT expect[_countof(seed)];
            memcpy(expect,seed,sizeof seed);
            if(k==3||k==4) expect[5]^=(inst&1)*t.delta;
            else if(k==5){
                for(UINT i=0;i<6*inst;++i){expect[6]|=1u<<((expect[5]+2)&31);expect[5]+=3;}
            } else expect[5]+=inst*(k==2?1:3)*t.delta;
            const float black[4]={};
            c->ClearRenderTargetView(view.Get(),black);
            c->UpdateSubresource(b.Get(),0,nullptr,seed,0,0);
            c->OMSetRenderTargetsAndUnorderedAccessViews(1,view.GetAddressOf(),nullptr,63,1,u.GetAddressOf(),nullptr);
            if(pass==0)c->Draw(n,0);
            else if(pass==1)c->DrawIndexedInstanced(n,inst,1,0,2);
            else{
                const UINT cmd[]={99,n,inst,1,0,2};
                c->UpdateSubresource(args.Get(),0,nullptr,cmd,0,0);
                c->DrawIndexedInstancedIndirect(args.Get(),4);
            }
            ID3D11UnorderedAccessView *none=nullptr;
            c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,63,1,&none,nullptr);
            c->CopyResource(staging.Get(),b.Get());c->CopyResource(read.Get(),rt.Get());
            auto check=[&](UINT id,UINT actual,UINT wanted){
                ++checks;
                if(actual!=wanted && ++failures<=18)
                    printf("FAIL719 gs=%s pass=%u id=%u got=%08x want=%08x\n",t.name,pass,id,actual,wanted);
            };
            D3D11_MAPPED_SUBRESOURCE m={};
            TRY(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
            for(UINT i=0;i<8;++i)check(i,((UINT*)m.pData)[i],expect[i]);
            c->Unmap(staging.Get(),0);
            TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
            for(UINT i=0;i<4;++i)check(8+i,((UINT*)((BYTE*)m.pData+(i/2)*m.RowPitch))[i%2],inst?0x3579abd:0);
            c->Unmap(read.Get(),0);
        }
    }
    printf("QA719 level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
#endif
