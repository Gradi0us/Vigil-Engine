// Independent slot 31 reference. Build twice with MSVC /EHsc /MT /O2.
// cl /DGENERATE_VB31 client_vb31.cpp d3dcompiler.lib /Fe:gen.exe
// gen.exe > shader_vb31.h
// cl /I. client_vb31.cpp d3d11.lib /Fe:vb31.exe
// Default requests FL11_1 only. --raster110 is the ordinary FL11_0 control.
// --probe attempts VS UAV stores on FL11_0 for replay diagnostics only.
// Shader binaries are embedded, so the guest does not need a compiler.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE_VB31
#include <d3dcompiler.h>
static bool emit(const char *name, const char *source, bool pixel, bool two, bool store) {
    const D3D_SHADER_MACRO defs[]={{"TWO",two?"1":"0"},{"STORE",store?"1":"0"},{nullptr,nullptr}};
    ComPtr<ID3DBlob> code,errors;
    if (FAILED(D3DCompile(source,strlen(source),nullptr,defs,nullptr,"main",
                          pixel?"ps_5_0":"vs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors))) {
        if (errors) fprintf(stderr,"%s\n",(const char *)errors->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    const BYTE *data=(const BYTE *)code->GetBufferPointer();
    for (size_t k=0;k<code->GetBufferSize();k++) printf("%u,%s",data[k],k%32==31?"\n":"");
    puts("};");
    return true;
}
int main() {
    const char *vs=R"(
        #if STORE
        RWByteAddressBuffer dst:register(u1);
        #endif
        void main(uint key:KEY,
                  #if TWO
                  uint bonus:BONUS,
                  #endif
                  uint i:SV_VertexID, out float4 p:SV_Position,
                  out nointerpolation uint tag:TEXCOORD0) {
            p=float4(i==2?3:-1,i==1?3:-1,0.25,1);
            tag=key+101*i;
            #if TWO
            tag+=bonus*19;
            #endif
            #if STORE
            dst.Store(4+4*i,tag);
            #endif
        }
    )";
    return !(emit("one",vs,false,false,false) && emit("two",vs,false,true,false)
        && emit("write1",vs,false,false,true) && emit("write2",vs,false,true,true)
        && emit("pixel",R"(
            uint main(float4 p:SV_Position, nointerpolation uint tag:TEXCOORD0):SV_Target {
                return tag+(uint)p.x+4*(uint)p.y;
            }
        )",true,false,false));
}
#else
#include <d3d11_1.h>
#include <shader_vb31.h>
#define TRY(x) do { HRESULT hr_=(x); if (FAILED(hr_)) { printf("FAILVB31 line=%d hr=%08lx\n",__LINE__,hr_); return 2; } } while (0)
static UINT checks,failures;
static void check(UINT actual,UINT expected,UINT pass,const char *what,UINT index) {
    checks++;
    if (actual!=expected && ++failures<=24)
        printf("FAILVB31 pass=%u %s[%u] got=%08x expected=%08x\n",pass,what,index,actual,expected);
}
int main(int argc,char **argv) {
    const bool rasterOnly=argc==2 && !strcmp(argv[1],"--raster110");
    if (argc>2 || (argc==2 && !rasterOnly && strcmp(argv[1],"--probe"))) return 3;
    const UINT probe=argc==2;
    const D3D_FEATURE_LEVEL request=probe?D3D_FEATURE_LEVEL_11_0:D3D_FEATURE_LEVEL_11_1;
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&request,1,
                                 D3D11_SDK_VERSION,&dev,&level,&ctx);
    if (FAILED(hr)) {
        printf("QAVB31 level=%x checks=0 failures=0 blocked=1 probe=%u hr=%08lx\n",level,probe,hr);
        return 4;
    }
    check(level,request,0,"returned",0);
    check(dev->GetFeatureLevel(),request,0,"device",0);
    ComPtr<ID3D11VertexShader> vs[4];
    const BYTE *code[]={one,two,write1,write2};
    const SIZE_T bytes[]={sizeof one,sizeof two,sizeof write1,sizeof write2};
    for (UINT j=0;j<(rasterOnly?2u:4u);j++) {
        hr=dev->CreateVertexShader(code[j],bytes[j],nullptr,&vs[j]);
        if (FAILED(hr)) {
            printf("QAVB31 level=%x checks=%u failures=%u blocked=1 probe=%u shader=%u hr=%08lx\n",
                   level,checks,failures,probe,j,hr);
            return 4;
        }
    }
    ComPtr<ID3D11PixelShader> ps;
    TRY(dev->CreatePixelShader(pixel,sizeof pixel,nullptr,&ps));
    ComPtr<ID3D11InputLayout> layouts[4];
    for (UINT j=0;j<4;j++) {
        UINT first=(j&1)?31:0;
        D3D11_INPUT_ELEMENT_DESC input[]={
            {"KEY",0,DXGI_FORMAT_R32_UINT,first,4,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"BONUS",0,DXGI_FORMAT_R32_UINT,31-first,4,D3D11_INPUT_PER_VERTEX_DATA,0}};
        const UINT dual=j>>1;
        TRY(dev->CreateInputLayout(input,1+dual,code[dual],bytes[dual],&layouts[j]));
    }

    // Both streams remain bound across all adjacent raster draws, including
    // changes from missing location 1 back to a real slot 0 or 31.
    const UINT streams[][8]={{99,98,11,97,12,96,13,95},{89,88,511,87,512,86,513,85}};
    const UINT indices[]={2,0,1};
    const UINT stride=8,offset=4;
    D3D11_BUFFER_DESC bd={sizeof streams[0],D3D11_USAGE_IMMUTABLE,D3D11_BIND_VERTEX_BUFFER,0,0,0};
    ComPtr<ID3D11Buffer> vb[2],ib;
    for (UINT k=0;k<2;k++) {
        D3D11_SUBRESOURCE_DATA init={streams[k],0,0};
        TRY(dev->CreateBuffer(&bd,&init,&vb[k]));
        ctx->IASetVertexBuffers(31*k,1,vb[k].GetAddressOf(),&stride,&offset);
    }
    bd.ByteWidth=sizeof indices;
    bd.BindFlags=D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init={indices,0,0};
    TRY(dev->CreateBuffer(&bd,&init,&ib));
    ctx->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->PSSetShader(ps.Get(),nullptr,0);

    ComPtr<ID3D11Buffer> dst,copy;
    bd={20,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&dst));
    bd={20,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(dev->CreateBuffer(&bd,nullptr,&copy));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;
    ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=5;
    ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> uav;
    TRY(dev->CreateUnorderedAccessView(dst.Get(),&ud,&uav));

    // Single-input layouts with the two-input shader exercise the missing
    // register path. A literal zero stream must not replace either user VB.
    struct Step { UINT layout,shader; };
    const Step steps[]={{1,0},{0,1},{2,1},{1,1},{3,1},{1,0},{2,1},{0,1},{1,0}};
    constexpr UINT count=sizeof steps/sizeof steps[0];
    D3D11_TEXTURE2D_DESC td={4*count,4,1,1,DXGI_FORMAT_R32_UINT,{1,0},
                             D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    ComPtr<ID3D11Texture2D> image,read;
    ComPtr<ID3D11RenderTargetView> color;
    TRY(dev->CreateTexture2D(&td,nullptr,&image));
    TRY(dev->CreateRenderTargetView(image.Get(),nullptr,&color));
    td.Usage=D3D11_USAGE_STAGING;
    td.BindFlags=0;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(dev->CreateTexture2D(&td,nullptr,&read));

    for (UINT pass=0;pass<8;pass++) {
        const bool store=pass%4>=2, indexed=pass%2!=0;
        if (rasterOnly && store) continue;
        const UINT draws=store?1:count;
        UINT expected[5]={0xa5a5a5a5,0xdeadbeef,0xdeadbeef,0xdeadbeef,0xbabeface};
        UINT tags[count]={};
        if (store) ctx->UpdateSubresource(dst.Get(),0,nullptr,expected,0,0);
        const float clear[4]={};
        ctx->ClearRenderTargetView(color.Get(),clear);
        if (store) ctx->OMSetRenderTargetsAndUnorderedAccessViews(1,color.GetAddressOf(),nullptr,
                                                                   1,1,uav.GetAddressOf(),nullptr);
        else ctx->OMSetRenderTargets(1,color.GetAddressOf(),nullptr);
        for (UINT k=0;k<draws;k++) {
            const Step s=store ? (pass<4?Step{1,2}:Step{2+pass%2,3}) : steps[pass<4?k:count-1-k];
            const UINT key=s.layout&1;
            D3D11_VIEWPORT vp={float(4*k),0,4,4,0,1};
            ctx->RSSetViewports(1,&vp);
            ctx->IASetInputLayout(layouts[s.layout].Get());
            ctx->VSSetShader(vs[s.shader].Get(),nullptr,0);
            if (indexed) ctx->DrawIndexed(3,0,0);
            else ctx->Draw(3,0);
            for (UINT i=0;i<3;i++) {
                const UINT j=2+2*i;
                const UINT value=streams[key][j]+101*i+(s.layout>=2?19*streams[1-key][j]:0);
                if (i==(indexed?indices[0]:0)) tags[k]=value;
                if (store) expected[i+1]=value;
            }
        }
        for (UINT j=0;j<2;j++) {
            ComPtr<ID3D11Buffer> actual;
            UINT gotStride=0,gotOffset=0;
            ctx->IAGetVertexBuffers(31*j,1,&actual,&gotStride,&gotOffset);
            check(actual.Get()==vb[j].Get(),1,pass,"buffer",31*j);
            check(gotStride,stride,pass,"stride",31*j);
            check(gotOffset,offset,pass,"offset",31*j);
        }
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        D3D11_MAPPED_SUBRESOURCE m={};
        if (store) {
            ctx->CopyResource(copy.Get(),dst.Get());
            TRY(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&m));
            for (UINT j=0;j<5;j++) check(((const UINT *)m.pData)[j],expected[j],pass,"word",j);
            ctx->Unmap(copy.Get(),0);
        }
        ctx->CopyResource(read.Get(),image.Get());
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        for (UINT y=0;y<4;y++) for (UINT x=0;x<4*count;x++) {
            UINT out;
            memcpy(&out,(const BYTE *)m.pData+y*m.RowPitch+4*x,4);
            check(out,x<draws*4?tags[x/4]+x+4*y:0,pass,"pixel",4*count*y+x);
        }
        ctx->Unmap(read.Get(),0);
        printf("QAVB31 pass=%u draws=%u indexed=%u store=%u failed=%u\n",pass,draws,UINT(indexed),UINT(store),failures);
    }
    TRY(dev->GetDeviceRemovedReason());
    printf("QAVB31 level=%x checks=%u failures=%u blocked=0 probe=%u rasterOnly=%u\n",
           level,checks,failures,probe,UINT(rasterOnly));
    return failures?1:0;
}
#endif
