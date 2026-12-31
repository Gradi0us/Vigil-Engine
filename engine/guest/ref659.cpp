// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE659
#include <d3dcompiler.h>
static bool shader(const char *name,const char *target,const char *src) {
    ComPtr<ID3DBlob> blob,error;
    if(FAILED(D3DCompile(src,strlen(src),nullptr,nullptr,nullptr,"main",target,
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
    return !(shader("fullscreen","vs_5_0",R"(
        float4 main(uint i:SV_VertexID):SV_Position {
            return float4(i==2?3:-1,i==1?3:-1,0,1);
        })") &&
      shader("color","ps_5_0","uint main():SV_Target {return 0x5392c761u;}") &&
      shader("terminal","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        void main(uint i:SV_VertexID,uint instance:SV_InstanceID) {
            uint slot=instance*128+i;
            data.InterlockedOr(slot*4,0xa0000000u|slot);
        })") &&
      shader("writer","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        float4 main(uint i:SV_VertexID,uint instance:SV_InstanceID):SV_Position {
            uint slot=instance*128+i;
            data.InterlockedOr(slot*4,0xa0000000u|slot);
            return float4(0,0,0,1);
        })") &&
      shader("atomic","cs_5_0",R"(
        RWByteAddressBuffer data:register(u0);
        [numthreads(32,1,1)] void main(uint3 id:SV_DispatchThreadID) {
            data.InterlockedAdd(4*(id.x%128),id.x+1);
        })"));
}
#else
#include <d3d11_1.h>
#include <shader659.h>
static ComPtr<ID3D11Device1> dev;
static ComPtr<ID3D11DeviceContext1> ctx;
static unsigned checks,failures,skipped;
static void check(bool hit,const char *name,UINT index){
    checks++;
    if(!hit && ++failures<=15) printf("FAIL %s %u\n",name,index);
}
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL line=%d hr=%08lx\n",__LINE__,h);failures++;return;}}while(0)
static UINT logic(UINT op,UINT a,UINT b){
    const UINT values[]={0,~0u,a,~a,b,~b,a&b,~(a&b),a|b,~(a|b),a^b,~(a^b),a&~b,~a&b,a|~b,~a|b};
    return values[op];
}
static void pixels(){
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(fullscreen,sizeof(fullscreen),nullptr,&vs));
    TRY(dev->CreatePixelShader(color,sizeof(color),nullptr,&ps));
    ComPtr<ID3D11Texture2D> rt,read;
    ComPtr<ID3D11RenderTargetView> view;
    D3D11_TEXTURE2D_DESC d={4,1,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(dev->CreateTexture2D(&d,nullptr,&rt));
    TRY(dev->CreateRenderTargetView(rt.Get(),nullptr,&view));
    d.BindFlags=0; d.Usage=D3D11_USAGE_STAGING; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(dev->CreateTexture2D(&d,nullptr,&read));
    D3D11_VIEWPORT vp={0,0,4,1,0,1};
    ctx->RSSetViewports(1,&vp);
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT dst[]={0,0xffffffff,0x12345678,0xf0ccaa33};
    for(UINT i=0;i<16;i++){
        D3D11_BLEND_DESC1 b={};
        b.RenderTarget[0]={FALSE,TRUE,D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,
            D3D11_BLEND_ONE,D3D11_BLEND_ZERO,D3D11_BLEND_OP_ADD,(D3D11_LOGIC_OP)i,15};
        ComPtr<ID3D11BlendState1> state;
        TRY(dev->CreateBlendState1(&b,&state));
        ctx->UpdateSubresource(rt.Get(),0,nullptr,dst,sizeof(dst),0);
        ctx->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
        ctx->OMSetBlendState(state.Get(),nullptr,~0u);
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->CopyResource(read.Get(),rt.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT j=0;j<4;j++)check(((UINT*)m.pData)[j]==logic(i,0x5392c761,dst[j]),"logic",4*i+j);
        ctx->Unmap(read.Get(),0);
    }
}
static void buffers(bool full,bool force,bool index16,bool indirect){
    ctx->ClearState();
    ComPtr<ID3D11Buffer> buf,read,indices,args;
    D3D11_BUFFER_DESC d={2048,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&d,nullptr,&buf));
    ComPtr<ID3D11UnorderedAccessView> u;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=512; ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    TRY(dev->CreateUnorderedAccessView(buf.Get(),&ud,&u));
    d={2048,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&d,nullptr,&read));
    ID3D11UnorderedAccessView *none=nullptr;
    for(UINT i=0;i<(full?64u:8u);++i){
        ComPtr<ID3D11UnorderedAccessView> got;
        ctx->CSSetUnorderedAccessViews(i,1,u.GetAddressOf(),nullptr);
        ctx->CSGetUnorderedAccessViews(i,1,&got);
        check(got.Get()==u.Get(),"CS UAV",i);
        ctx->CSSetUnorderedAccessViews(i,1,&none,nullptr);
        got.Reset();
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,i,1,u.GetAddressOf(),nullptr);
        ctx->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,i,1,&got);
        check(got.Get()==u.Get(),"OM UAV",i);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,i,1,&none,nullptr);
    }
    UINT zero[4]={};
    ComPtr<ID3D11ComputeShader> cs;
    TRY(dev->CreateComputeShader(atomic,sizeof(atomic),nullptr,&cs));
    ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
    ctx->CSSetShader(cs.Get(),nullptr,0);
    ctx->CSSetUnorderedAccessViews(0,1,u.GetAddressOf(),nullptr);
    ctx->Dispatch(8,1,1);
    ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read.Get(),buf.Get());
    D3D11_MAPPED_SUBRESOURCE m={};
    TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
    for(UINT i=0;i<128;++i)check(((UINT*)m.pData)[i]==2*i+130,"CS atomic",i);
    ctx->Unmap(read.Get(),0);
    if(!full&&!force){skipped++;return;}
    bool directOnly=force;
    ComPtr<ID3D11VertexShader> vs;
    TRY(dev->CreateVertexShader(directOnly?terminal:writer,directOnly?sizeof(terminal):sizeof(writer),nullptr,&vs));
    ctx->VSSetShader(vs.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    UINT ix[64];for(UINT i=0;i<64;++i)ix[i]=2*(63-i);
    unsigned short shortIx[64];for(UINT i=0;i<64;++i) shortIx[i]=(unsigned short)ix[i];
    d={index16?128u:256u,D3D11_USAGE_IMMUTABLE,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA s={index16?(void*)shortIx:(void*)ix,0,0};
    TRY(dev->CreateBuffer(&d,&s,&indices));
    ctx->IASetIndexBuffer(indices.Get(),index16?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R32_UINT,0);
    UINT params[]={0xdeadbeef,64,3,0,0,0};
    d={sizeof(params),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    s.pSysMem=params;
    TRY(dev->CreateBuffer(&d,&s,&args));
    for(UINT kind=0;kind<6;++kind){
        if(directOnly && !indirect && kind>=4){ skipped++;continue; }
        ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,u.GetAddressOf(),nullptr);
        switch(kind){
        case 0:ctx->Draw(64,0);break;
        case 1:ctx->DrawIndexed(64,0,0);break;
        case 2:ctx->DrawInstanced(64,3,0,0);break;
        case 3:ctx->DrawIndexedInstanced(64,3,0,0,0);break;
        case 4:ctx->DrawInstancedIndirect(args.Get(),4);break;
        case 5:ctx->DrawIndexedInstancedIndirect(args.Get(),4);break;
        }
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
        ctx->CopyResource(read.Get(),buf.Get());
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT i=0;i<512;++i){
            bool hit=i/128<(kind<2?1u:3u) && ((kind&1)?i%2==0:i%128<64);
            check(((UINT*)m.pData)[i]==(hit?(0xa0000000u|i):0),"VS atomic",kind*512+i);
        }
        ctx->Unmap(read.Get(),0);
    }
}
static void resource(){
    ctx->ClearState();
    D3D11_BUFFER_DESC d={65536,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
    ComPtr<ID3D11Buffer> cb;
    TRY(dev->CreateBuffer(&d,nullptr,&cb));
    for(UINT i=0;i<512;i++){
        UINT start=(i%128)*16,count=16*(1+i/128),a=0,b=0;
        ComPtr<ID3D11Buffer> got;
        ctx->VSSetConstantBuffers1(i%14,1,cb.GetAddressOf(),&start,&count);
        ctx->VSGetConstantBuffers1(i%14,1,&got,&a,&b);
        check(got.Get()==cb.Get()&&a==start&&b==count,"CB range",i);
    }
}
static void state_matrix(bool full){
    UINT formats=0;
    for(UINT index=1;index<=99;++index){
        DXGI_FORMAT fmt=(DXGI_FORMAT)index;
        UINT support=0;
        D3D11_FEATURE_DATA_FORMAT_SUPPORT f={fmt,0};
        HRESULT a=dev->CheckFormatSupport(fmt,&support);
        HRESULT b=dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT,&f,sizeof(f));
        check(SUCCEEDED(a)==SUCCEEDED(b)&& (FAILED(a)||support==f.OutFormatSupport),"format agreement",index);
        if(SUCCEEDED(a)&&(support&D3D11_FORMAT_SUPPORT_TEXTURE2D)){
            ++formats;
            D3D11_TEXTURE2D_DESC td={16,16,1,1,fmt,{1,0},D3D11_USAGE_DEFAULT,0,0,0};
            ComPtr<ID3D11Texture2D> t;
            check(SUCCEEDED(dev->CreateTexture2D(&td,nullptr,&t))&&t,"advertised texture",index);
        }
    }
    check(formats>=40,"format minimum",formats);
    for(UINT i=0;i<32;i++){
        D3D11_RASTERIZER_DESC1 r={};
        r.FillMode=i&1?D3D11_FILL_SOLID:D3D11_FILL_WIREFRAME;
        r.CullMode=i&2?D3D11_CULL_FRONT:D3D11_CULL_BACK;
        r.FrontCounterClockwise=(i>>2)&1;
        r.DepthClipEnable=(i>>3)&1;
        r.ScissorEnable=(i>>4)&1;
        ComPtr<ID3D11RasterizerState1> state;
        TRY(dev->CreateRasterizerState1(&r,&state));
        D3D11_RASTERIZER_DESC1 got={};
        state->GetDesc1(&got);
        check(!memcmp(&got,&r,sizeof(r)),"raster",i);
    }
    if(full){
        {
            D3D11_RASTERIZER_DESC1 r={};
            r.FillMode=D3D11_FILL_SOLID;
            r.CullMode=D3D11_CULL_NONE;
            r.DepthClipEnable=TRUE;
            r.ForcedSampleCount=1;
            ComPtr<ID3D11RasterizerState1> state;
            TRY(dev->CreateRasterizerState1(&r,&state));
            D3D11_RASTERIZER_DESC1 got={};
            state->GetDesc1(&got);
            check(got.ForcedSampleCount==1,"forced sample count",1);
        }
    }
    for(UINT i=1;i<=24;i++){
        D3D11_BUFFER_DESC bd={i*16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER|
          (1u<<(i%2)),0,0,0};
        ComPtr<ID3D11Buffer> bad;
        check(dev->CreateBuffer(&bd,nullptr,&bad)==E_INVALIDARG&&!bad,"invalid CB bind",i);
    }
}
int main(int argc,char **argv){
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},actual={};
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&actual,&c);
    if(FAILED(hr)||FAILED(d.As(&dev))||FAILED(c.As(&ctx)))return 2;
    D3D11_FEATURE_DATA_D3D11_OPTIONS opt={};
    if(FAILED(dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&opt,sizeof(opt))))return 3;
    bool full=actual==levels[0];
    printf("level=%x logic=%d offset=%d\n",actual,opt.OutputMergerLogicOp,opt.ConstantBufferOffsetting);
    state_matrix(full);
    if(full||opt.OutputMergerLogicOp)pixels();else skipped++;
    if(full||opt.ConstantBufferOffsetting)resource();else skipped++;
    bool indirect=argc==2&&(!strcmp(argv[1],"--all-vs")||!strcmp(argv[1],"--all-vs16"));
    bool index16=argc==2&&(!strcmp(argv[1],"--exercise-vs16")||!strcmp(argv[1],"--all-vs16"));
    buffers(full,indirect||index16||(argc==2&&strcmp(argv[1],"--exercise-vs")==0),index16,indirect);
    ctx->ClearState();
    printf("QA659 level=%x checks=%u failures=%u skipped=%u\n",actual,checks,failures,skipped);
    return failures?1:full?0:4;
}
#endif
