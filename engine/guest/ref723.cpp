// Strict D3D11.1 device creation + simultaneous vertex UAV writes and raster output.
// --fl110 is an explicit control. Never retry a failed request at a lower level.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#ifdef GENERATE723
#include <d3dcompiler.h>
static bool compile(const char* name, const char* target, const char* code) {
    ComPtr<ID3DBlob> blob, errors;
    HRESULT hr=D3DCompile(code,strlen(code),nullptr,nullptr,nullptr,"main",target,
                          D3DCOMPILE_ENABLE_STRICTNESS,0,&blob,&errors);
    if (FAILED(hr)) {
        fprintf(stderr,"%s hr=%08lx\n",name,hr);
        if (errors) fprintf(stderr,"%s\n",(const char*)errors->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    const BYTE* bytes=(const BYTE*)blob->GetBufferPointer();
    for (size_t i=0;i<blob->GetBufferSize();i++) printf("%u,%s",bytes[i],i%32==31?"\n":"");
    puts("};");
    return true;
}
int main() {
    return !(compile("writer","vs_5_0",R"(
        RWByteAddressBuffer dst : register(u1);
        float4 main(uint id : SV_VertexID) : SV_Position {
            uint ticket;
            dst.InterlockedAdd(4,1,ticket);
            dst.Store(8+4*id,0x72300000u+(id<<8)+ticket);
            return float4(id==2?3:-1,id==1?3:-1,0,1);
        })") && compile("pixel","ps_5_0",R"(
        uint main() : SV_Target { return 0x723b100u; }
        )"));
}
#else
#include <d3d11.h>
#include <shader723.h>
static UINT checks,failures;
static void check(const char* label,UINT index,UINT seen,UINT expected) {
    ++checks;
    if (seen!=expected) {
        ++failures;
        printf("FAIL723 %s[%u] seen=%08x expected=%08x\n",label,index,seen,expected);
    }
}
#define TRY(x) do { HRESULT result=(x); if(FAILED(result)){printf("FAIL723 line=%d hr=%08lx\n",__LINE__,result);return 2;} } while(0)
static int draw(ID3D11Device* device,ID3D11DeviceContext* c) {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    TRY(device->CreateVertexShader(writer,sizeof writer,nullptr,&vs));
    TRY(device->CreatePixelShader(pixel,sizeof pixel,nullptr,&ps));
    c->VSSetShader(vs.Get(),nullptr,0);
    c->PSSetShader(ps.Get(),nullptr,0);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D11_RASTERIZER_DESC rd={};
    rd.FillMode=D3D11_FILL_SOLID;
    rd.CullMode=D3D11_CULL_NONE;
    rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;
    TRY(device->CreateRasterizerState(&rd,&rs));
    c->RSSetState(rs.Get());
    D3D11_VIEWPORT vp={0,0,4,4,0,1};
    c->RSSetViewports(1,&vp);

    ComPtr<ID3D11Texture2D> rt,pixels;
    D3D11_TEXTURE2D_DESC td={4,4,1,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    TRY(device->CreateTexture2D(&td,nullptr,&rt));
    ComPtr<ID3D11RenderTargetView> rtv;
    TRY(device->CreateRenderTargetView(rt.Get(),nullptr,&rtv));
    td.Usage=D3D11_USAGE_STAGING;
    td.BindFlags=0;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(device->CreateTexture2D(&td,nullptr,&pixels));

    const UINT initial[]={0xfeedfaceu,17,0,0,0,0xdecafbadu};
    D3D11_SUBRESOURCE_DATA seed={initial,0,0};
    ComPtr<ID3D11Buffer> dst,read;
    D3D11_BUFFER_DESC bd={sizeof initial,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    TRY(device->CreateBuffer(&bd,&seed,&dst));
    bd={sizeof initial,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(device->CreateBuffer(&bd,nullptr,&read));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;
    ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=ARRAYSIZE(initial);
    ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    ComPtr<ID3D11UnorderedAccessView> uav;
    TRY(device->CreateUnorderedAccessView(dst.Get(),&ud,&uav));

    const float clear[4]={};
    c->ClearRenderTargetView(rtv.Get(),clear);
    c->OMSetRenderTargetsAndUnorderedAccessViews(1,rtv.GetAddressOf(),nullptr,1,1,uav.GetAddressOf(),nullptr);
    c->Draw(3,0);
    ID3D11UnorderedAccessView* none=nullptr;
    c->OMSetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,1,1,&none,nullptr);
    c->CopyResource(read.Get(),dst.Get());
    c->CopyResource(pixels.Get(),rt.Get());

    D3D11_MAPPED_SUBRESOURCE m={};
    TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
    const UINT* words=(const UINT*)m.pData;
    printf("QA723 counter=%u data=%08x,%08x,%08x\n",words[1],words[2],words[3],words[4]);
    check("guard",0,words[0],initial[0]);
    check("counter",1,words[1],initial[1]+3);
    check("guard",5,words[5],initial[5]);
    // Vertex execution order is unspecified. Require all three distinct old values.
    UINT mask=0;
    for (UINT i=0;i<3;i++) {
        check("vertex",i,words[i+2]&0xffffff00u,0x72300000u+(i<<8));
        UINT index=(words[i+2]&255u)-initial[1];
        if(index<3)mask|=1u<<index;
    }
    check("ticketMask",0,mask,7);
    c->Unmap(read.Get(),0);
    TRY(c->Map(pixels.Get(),0,D3D11_MAP_READ,0,&m));
    for(UINT y=0;y<4;y++) {
        const UINT* row=(const UINT*)((const BYTE*)m.pData+y*m.RowPitch);
        for(UINT x=0;x<4;x++)check("pixel",4*y+x,row[x],0x723b100u);
    }
    c->Unmap(pixels.Get(),0);
    return failures?1:0;
}
int main(int argc,char** argv) {
    const bool control=argc==2 && strcmp(argv[1],"--fl110")==0;
    if(argc!=1 && !control){ puts("Usage: ref723.exe [--fl110]");return 3; }
    const D3D_FEATURE_LEVEL request=control?D3D_FEATURE_LEVEL_11_0:D3D_FEATURE_LEVEL_11_1;
    D3D_FEATURE_LEVEL level={};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&request,1,
                                  D3D11_SDK_VERSION,&device,&level,&context);
    printf("QA723 request=%x control=%u hr=%08lx selected=%x\n",request,UINT(control),hr,level);
    int rc=4;
    if(SUCCEEDED(hr) && device && context) {
        check("selected",0,level,request);
        check("GetFeatureLevel",0,device->GetFeatureLevel(),request);
        if(!failures)rc=draw(device.Get(),context.Get());
    }
    if(rc==2)++failures;
    printf("QA723 level=%x checks=%u failures=%u blocked=%u\n",level,checks,failures,UINT(rc==4));
    return rc;
}
#endif
