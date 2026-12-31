// MSVC x64, chạy trong thư mục tạm
// cl /W4 /WX /O2 /MT /EHsc /utf-8 /DGENERATE721 ref721.cpp d3dcompiler.lib /Fe:gen721.exe
// gen721.exe > shader721.h
// cl /W4 /WX /O2 /MT /EHsc /utf-8 /I. ref721.cpp d3d11.lib
#include <windows.h>
#include <cstdio>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE721
#include <d3dcompiler.h>
static bool shader(const char *name, const char *src) {
    ComPtr<ID3DBlob> code, error;
    if(FAILED(D3DCompile(src,strlen(src),nullptr,nullptr,nullptr,"main","cs_5_0",
                         D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&error))) {
        if(error) fprintf(stderr,"%s\n",(const char*)error->GetBufferPointer());
        return false;
    }
    printf("static const unsigned char %s[]={\n",name);
    for(size_t i=0;i<code->GetBufferSize();++i)
        printf("%u,%s",((BYTE*)code->GetBufferPointer())[i],i%32==31?"\n":"");
    puts("};");
    return true;
}
int main() {
    return !(shader("typed721",R"(
        RWTexture2D<uint> a:register(u0);
        RWTexture2D<int> b:register(u1);
        RWTexture2D<float> c:register(u2);
        [numthreads(4,1,1)] void main(uint3 tid:SV_DispatchThreadID){
            uint2 p=tid.xy;
            if(tid.x==0) { InterlockedMin(a[p],7u); InterlockedMin(b[p],7); }
            if(tid.x==1) { InterlockedMax(a[p],7u); InterlockedMax(b[p],7); }
            if(tid.x==2) { InterlockedAdd(a[p],5u); InterlockedAdd(b[p],5); }
            if(tid.x==3) { InterlockedXor(a[p],0x0fu); InterlockedXor(b[p],15); }
            c[p]=c[p]*2.0f+1.0f;
        })") && shader("sample721",R"(
        Texture2D<float4> src:register(t0);
        RWTexture2D<uint> dst:register(u0);
        [numthreads(4,1,1)] void main(uint3 tid:SV_DispatchThreadID) {
            uint4 v=(uint4)round(saturate(src.Load(int3(tid.xy,0)))*255.0);
            dst[tid.xy]=v.x|(v.y<<8)|(v.z<<16)|(v.w<<24);
        })"));
}
#else
#include <d3d11_1.h>
#include <shader721.h>
static UINT checks, failures;
static ComPtr<ID3D11Device> dev;
static ComPtr<ID3D11DeviceContext> ctx;
static void verify(bool ok,const char *label,UINT fmt,UINT actual=0) {
    checks++;
    if(!ok) {
        failures++;
        printf("FAIL721 %s fmt=%u got=%08x\n",label,fmt,actual);
    }
}
#define TRY(x) do {HRESULT hr=(x); if(FAILED(hr)){printf("FAIL721 line=%d hr=%08lx\n",__LINE__,hr);failures++;return;}}while(0)
static void formats() {
    // Kiểm tra hợp đồng DXGI độc lập với tính năng mà VkFormat cùng bố cục cung cấp.
    for(UINT i:{19u,20u,21u,22u,26u,27u,28u,29u,39u,40u,41u,42u,43u,44u,45u,46u,47u,
                53u,55u,56u,67u,70u,71u,72u,85u,86u,88u,91u,93u,115u}) {
        auto fmt=(DXGI_FORMAT)i;
        UINT mask=0;
        D3D11_FEATURE_DATA_FORMAT_SUPPORT a={fmt,0};
        D3D11_FEATURE_DATA_FORMAT_SUPPORT2 b={fmt,0};
        TRY(dev->CheckFormatSupport(fmt,&mask));
        TRY(dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT,&a,sizeof a));
        HRESULT hr=dev->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2,&b,sizeof b);
        UINT m2=b.OutFormatSupport2;
        printf("FMT721 fmt=%u support=%x support2=%x hr=%08lx\n",i,mask,m2,hr);
        verify(mask==a.OutFormatSupport && (mask&D3D11_FORMAT_SUPPORT_TEXTURE2D),"api",i,mask);
        verify(hr==S_OK || (hr==E_FAIL && !m2),"support2_result",i,m2);
        if(i==41||i==42||i==43||i==26||i==28||i==56) {
            UINT required2=i==41?0xc8:i==42||i==43?0xff:0x80;
            verify(hr==S_OK && (m2&required2)==required2,"typed_ops",i,m2);
            verify((mask&D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW)!=0,"typed_view",i,mask);
        } else if(i!=85 && i!=86 && i!=115) {
            verify(!(mask&D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW) && !(m2&0xff),"no_typed",i,m2);
        }
        if(i==39||i==41||i==53||i==56)
            verify((mask&D3D11_FORMAT_SUPPORT_TEXTURE3D)!=0,"3D",i,mask);
        if(i==26||i==67||i==85||i==86||i==115)
            verify(!(mask&D3D11_FORMAT_SUPPORT_CAST_WITHIN_BIT_LAYOUT),"no_cast",i,mask);
        if(i==21||i==22||i==46||i==47)
            verify((mask&D3D11_FORMAT_SUPPORT_MULTISAMPLE_LOAD)!=0,"ms_load",i,mask);
        if(i==22||i==47)
            verify(!(mask&(D3D11_FORMAT_SUPPORT_SHADER_SAMPLE|D3D11_FORMAT_SUPPORT_SHADER_GATHER)),"stencil",i,mask);
    }
}
static void views() {
    for(UINT i:{39u,41u,53u,56u}) {
        D3D11_TEXTURE3D_DESC td={4,4,4,1,(DXGI_FORMAT)i,D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0};
        ComPtr<ID3D11Texture3D> tex;
        TRY(dev->CreateTexture3D(&td,nullptr,&tex));
        D3D11_SHADER_RESOURCE_VIEW_DESC sd={};
        sd.Format=i<53?DXGI_FORMAT_R32_FLOAT:DXGI_FORMAT_R16_UNORM;
        sd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE3D;
        sd.Texture3D.MipLevels=1;
        ComPtr<ID3D11ShaderResourceView> srv;
        TRY(dev->CreateShaderResourceView(tex.Get(),&sd,&srv));
        verify(srv!=nullptr,"3D_SRV",i);
    }
    D3D11_TEXTURE2D_DESC desc={4,4,1,1,DXGI_FORMAT_R8G8B8A8_TYPELESS,{1,0},D3D11_USAGE_DEFAULT,
        D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,0,0};
    ComPtr<ID3D11Texture2D> tex;
    TRY(dev->CreateTexture2D(&desc,nullptr,&tex));
    for(UINT i:{27u,28u,29u,30u}) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
        ud.ViewDimension=D3D11_UAV_DIMENSION_TEXTURE2D;
        ud.Format=(DXGI_FORMAT)i;
        ComPtr<ID3D11UnorderedAccessView> view;
        HRESULT hr=dev->CreateUnorderedAccessView(tex.Get(),&ud,&view);
        verify(i==27||i==29 ? hr==E_INVALIDARG && !view : hr==S_OK && view,"uav_creation",i,hr);
    }
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    for(UINT i:{5u,19u,44u,67u,88u,93u,29u,91u}) {
        desc.Format=(DXGI_FORMAT)i;
        ComPtr<ID3D11Texture2D> image;
        HRESULT hr=dev->CreateTexture2D(&desc,nullptr,&image);
        bool srgb=i==29||i==91;
        verify(srgb ? hr==S_OK && image : hr==E_INVALIDARG && !image,"uav_texture",i,hr);
        if(srgb && image) {
            ComPtr<ID3D11UnorderedAccessView> view;
            hr=dev->CreateUnorderedAccessView(image.Get(),nullptr,&view);
            verify(hr==E_INVALIDARG && !view,"uav_srgb_default",i,hr);
        }
    }
}
static void readback(ID3D11Texture2D *src,const UINT *expected,UINT fmt) {
    D3D11_TEXTURE2D_DESC td={};
    src->GetDesc(&td);
    td.BindFlags=0;
    td.Usage=D3D11_USAGE_STAGING;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> read;
    TRY(dev->CreateTexture2D(&td,nullptr,&read));
    ctx->CopyResource(read.Get(),src);
    D3D11_MAPPED_SUBRESOURCE m={};
    TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
    const UINT *data=(const UINT*)m.pData;
    for(UINT j=0;j<4;j++) verify(data[j]==expected[j],"texel",fmt,data[j]);
    ctx->Unmap(read.Get(),0);
}
static void dispatch(ID3D11ComputeShader *cs,ID3D11UnorderedAccessView **uav,UINT count) {
    ctx->CSSetShader(cs,nullptr,0);
    ctx->CSSetUnorderedAccessViews(0,count,uav,nullptr);
    ctx->Dispatch(1,1,1);
    ID3D11UnorderedAccessView *empty[3]={};
    ctx->CSSetUnorderedAccessViews(0,count,empty,nullptr);
}
static void typed() {
    ComPtr<ID3D11ComputeShader> cs;
    TRY(dev->CreateComputeShader(typed721,sizeof typed721,nullptr,&cs));
    UINT bits[]={0xfffffffeu,0xfffffffeu,0xfffffffeu,0xfffffffeu};
    float values[]={-1.0f,0.0f,1.0f,2.0f};
    ComPtr<ID3D11Texture2D> tex[3];
    ComPtr<ID3D11UnorderedAccessView> views[3];
    ID3D11UnorderedAccessView *uav[3]={};
    const UINT expected[3][4]={{7,0xfffffffeu,3,0xfffffff1u},{0xfffffffeu,7,3,0xfffffff1u},
                               {0xbf800000,0x3f800000,0x40400000,0x40a00000}};
    const UINT ids[]={42,43,41};
    for(UINT j=0;j<3;j++) {
        D3D11_TEXTURE2D_DESC td={4,1,1,1,(DXGI_FORMAT)ids[j],{1,0},D3D11_USAGE_DEFAULT,
                                    D3D11_BIND_UNORDERED_ACCESS,0,0};
        D3D11_SUBRESOURCE_DATA init={j==2?(void*)values:(void*)bits,16,16};
        TRY(dev->CreateTexture2D(&td,&init,&tex[j]));
        TRY(dev->CreateUnorderedAccessView(tex[j].Get(),nullptr,&views[j]));
        uav[j]=views[j].Get();
    }
    dispatch(cs.Get(),uav,3);
    for(UINT j=0;j<3;j++)readback(tex[j].Get(),expected[j],ids[j]);
}
static void packed() {
    ComPtr<ID3D11ComputeShader> cs;
    TRY(dev->CreateComputeShader(sample721,sizeof sample721,nullptr,&cs));
    const UINT expected[]={0xff0000ff,0xff00ff00,0xffff0000,0xffffffff};
    const WORD pixels[][4]={{0xf800,0x07e0,0x001f,0xffff},{0xfc00,0x83e0,0x801f,0xffff},{0xff00,0xf0f0,0xf00f,0xffff}};
    const UINT ids[]={85,86,115};
    for(UINT j=0;j<3;j++) {
        D3D11_TEXTURE2D_DESC td={4,1,1,1,(DXGI_FORMAT)ids[j],{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0};
        D3D11_SUBRESOURCE_DATA init={pixels[j],8,8};
        ComPtr<ID3D11Texture2D> src,dst;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11UnorderedAccessView> uav;
        TRY(dev->CreateTexture2D(&td,&init,&src));
        TRY(dev->CreateShaderResourceView(src.Get(),nullptr,&srv));
        td.Format=DXGI_FORMAT_R32_UINT;
        td.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
        TRY(dev->CreateTexture2D(&td,nullptr,&dst));
        TRY(dev->CreateUnorderedAccessView(dst.Get(),nullptr,&uav));
        ctx->CSSetShaderResources(0,1,srv.GetAddressOf());
        dispatch(cs.Get(),uav.GetAddressOf(),1);
        ID3D11ShaderResourceView *nil=nullptr;
        ctx->CSSetShaderResources(0,1,&nil);
        readback(dst.Get(),expected,ids[j]);
    }
}
int main() {
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,
                                 D3D11_SDK_VERSION,&dev,&level,&ctx)))return 2;
    formats();
    views();
    typed();
    packed();
    printf("QA721 level=%x checks=%u failures=%u blocked=0\n",level,checks,failures);
    return failures?1:0;
}
#endif
