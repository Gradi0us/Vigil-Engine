// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE698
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
    return !(shader("writer","vs_5_0",R"(
        RWByteAddressBuffer data:register(u1);
        float4 main(float2 p:POSITION,uint v:TEXCOORD0,uint i:SV_VertexID,uint j:SV_InstanceID):SV_Position {
            data.InterlockedOr((j*8+i)*4,v+i);
            return float4(p,0,1);
        })") &&
        shader("color","ps_5_0","uint main():SV_Target {return 0x5392c761u;}"));
}
#else
#include <d3d11_1.h>
#include <shader698.h>
#define EXPECT_PIXEL(i) 0x5392c761u
static ComPtr<ID3D11Device1> dev;
static ComPtr<ID3D11DeviceContext1> ctx;
static unsigned checks,failures;
static void check(bool hit,const char *name,UINT index){
    checks++;
    if(!hit && ++failures<=15) printf("FAIL %s %u\n",name,index);
}
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL line=%d hr=%08lx\n",__LINE__,h);failures++;return;}}while(0)
static void pixels(){
    ctx->ClearState();
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreateVertexShader(writer,sizeof(writer),nullptr,&vs));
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
    ComPtr<ID3D11Buffer> buf,rb,indices;
    D3D11_BUFFER_DESC bd={2048,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&buf));
    ComPtr<ID3D11UnorderedAccessView> u;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=512; ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    TRY(dev->CreateUnorderedAccessView(buf.Get(),&ud,&u));
    bd={2048,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&rb));
    ID3D11UnorderedAccessView *none=nullptr;
    const UINT ix[]={99,0,1,2};
    bd={sizeof(ix),D3D11_USAGE_IMMUTABLE,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={ix,0,0};
    TRY(dev->CreateBuffer(&bd,&init,&indices));
    ctx->IASetIndexBuffer(indices.Get(),DXGI_FORMAT_R32_UINT,0);
    D3D11_INPUT_ELEMENT_DESC desc[]={
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,4,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32_UINT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,2}};
    ComPtr<ID3D11InputLayout> layout;
    TRY(dev->CreateInputLayout(desc,2,writer,sizeof(writer),&layout));
    ctx->IASetInputLayout(layout.Get());
    const float verts[]={9, 9,0,0, 9,-1,-1, 9,-1,3, 9,3,-1};
    const UINT values[]={99,11,100,200,300};
    const UINT args[]={0,3,4,1,1, 3,4,1,1,1, 3,4,1,~0u,1};
    const USHORT indices16[]={99,2,3,4};
    ComPtr<ID3D11Buffer> ib16;
    bd.ByteWidth=sizeof(indices16);init.pSysMem=indices16;
    TRY(dev->CreateBuffer(&bd,&init,&ib16));
    ComPtr<ID3D11Buffer> pos,val,arg;
    bd={sizeof(verts),D3D11_USAGE_IMMUTABLE,D3D11_BIND_VERTEX_BUFFER,0,0,0};
    init.pSysMem=verts;TRY(dev->CreateBuffer(&bd,&init,&pos));
    bd.ByteWidth=sizeof(values);init.pSysMem=values;TRY(dev->CreateBuffer(&bd,&init,&val));
    bd={sizeof(args),D3D11_USAGE_DEFAULT,0,0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&arg));
    ctx->UpdateSubresource(arg.Get(),0,nullptr,args,0,0);
    UINT strides[]={12,4},offsets[]={4,4};
    ID3D11Buffer *buffers[]={pos.Get(),val.Get()};
    ctx->IASetVertexBuffers(0,2,buffers,strides,offsets);
    for(UINT pass=0;pass<6;++pass){
        UINT zero[4]={};
        ctx->ClearUnorderedAccessViewUint(u.Get(),zero);
        ctx->UpdateSubresource(rt.Get(),0,nullptr,zero,sizeof(zero),0);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(1,view.GetAddressOf(),nullptr,1,1,u.GetAddressOf(),nullptr);
        if(pass==0)ctx->DrawInstanced(3,4,1,1);
        if(pass==1)ctx->DrawIndexedInstanced(3,4,1,1,1);
        if(pass==2)ctx->DrawInstancedIndirect(arg.Get(),4);
        if(pass==3)ctx->DrawIndexedInstancedIndirect(arg.Get(),20);
        if(pass==4)ctx->IASetIndexBuffer(ib16.Get(),DXGI_FORMAT_R16_UINT,0);
        if(pass==4)ctx->DrawIndexedInstanced(3,4,1,-1,1);
        if(pass==5)ctx->DrawIndexedInstancedIndirect(arg.Get(),40);
        ctx->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
        ctx->CopyResource(read.Get(),rt.Get());
        ctx->CopyResource(rb.Get(),buf.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT i=0;i<4;++i){
            UINT got=((UINT*)m.pData)[i];
            if(got!=EXPECT_PIXEL(i)) printf("QA698 pass=%u pixel=%u got=%u expected=%u\n",pass,i,got,EXPECT_PIXEL(i));
            check(got==EXPECT_PIXEL(i),"raster",pass*4+i);
        }
        ctx->Unmap(read.Get(),0);
        TRY(ctx->Map(rb.Get(),0,D3D11_MAP_READ,0,&m));
        for(UINT i=0;i<32;++i){
            UINT vertex=i%8,first=pass>=4?2u:0u;
            UINT got=((UINT*)m.pData)[i],want=vertex>=first&&vertex<first+3?100*(1+i/16)+vertex:0;
            if(got!=want)printf("FAIL698 pass=%u slot=%u got=%u want=%u\n",pass,i,got,want);
            check(got==want,"UAV",pass*32+i);
        }
        ctx->Unmap(rb.Get(),0);
    }
}
int main(){
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},actual={};
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&actual,&c);
    if(FAILED(hr)||FAILED(d.As(&dev))||FAILED(c.As(&ctx)))return 2;
    pixels();
    printf("QA698 level=%x checks=%u failures=%u\n",actual,checks,failures);
    return failures?1:0;
}
#endif
