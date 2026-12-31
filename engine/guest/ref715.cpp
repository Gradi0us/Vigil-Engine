// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <initializer_list>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE715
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
    return !(shader("csf","cs_5_0",R"(
        RWTexture2D<float> src:register(u0);
        RWTexture2D<float> dst:register(u1);
        [numthreads(4,1,1)] void main(uint i:SV_GroupIndex) {
            dst[uint2(i,0)]=src[uint2(3-i,0)]+1.0;
        })") &&
        shader("csi","cs_5_0",R"(
        RWTexture2D<int> src:register(u0);
        RWTexture2D<int> dst:register(u1);
        [numthreads(4,1,1)] void main(uint i:SV_GroupIndex) {
            dst[uint2(i,0)]=src[uint2(3-i,0)]-7;
        })") &&
        shader("csu","cs_5_0",R"(
        RWTexture2D<uint> src:register(u0);
        RWTexture2D<uint> dst:register(u1);
        [numthreads(4,1,1)] void main(uint i:SV_GroupIndex) {
            dst[uint2(i,0)]=src[uint2(3-i,0)]^0x12345678u;
        })"));
}
#else
#include <d3d11_1.h>
#include <shader715.h>
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL715 line=%d hr=%08lx\n",__LINE__,h);return 2;}}while(0)
int main(){
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&dev,&level,&ctx));
    const UINT floats[]={0x3f800000,0x40400000,0x40e00000,0x41700000}; // 1,3,7,15
    const UINT ints[]={0xf0000001,0x7fffffff,0x12345678,0};
    const UINT want[]={0x41800000,0x41000000,0x40800000,0x40000000};
    UINT failures=0;
    for(DXGI_FORMAT fmt:{DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32_SINT,DXGI_FORMAT_R32_UINT}){
        bool fl=fmt==DXGI_FORMAT_R32_FLOAT,si=fmt==DXGI_FORMAT_R32_SINT;
        ComPtr<ID3D11ComputeShader> cs;
        TRY(dev->CreateComputeShader(fl?csf:si?csi:csu,fl?sizeof(csf):si?sizeof(csi):sizeof(csu),nullptr,&cs));
        ctx->CSSetShader(cs.Get(),nullptr,0);
        D3D11_TEXTURE2D_DESC d={4,1,1,1,fmt,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,0};
        D3D11_SUBRESOURCE_DATA init={fl?floats:ints,sizeof(ints),0};
        ComPtr<ID3D11Texture2D> src,dst,read;
        TRY(dev->CreateTexture2D(&d,&init,&src));
        TRY(dev->CreateTexture2D(&d,nullptr,&dst));
        d.BindFlags=0;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        TRY(dev->CreateTexture2D(&d,nullptr,&read));
        ComPtr<ID3D11UnorderedAccessView> a,b;
        TRY(dev->CreateUnorderedAccessView(src.Get(),nullptr,&a));
        TRY(dev->CreateUnorderedAccessView(dst.Get(),nullptr,&b));
        ID3D11UnorderedAccessView *views[]={a.Get(),b.Get()},*none[2]={};
        ctx->CSSetUnorderedAccessViews(0,2,views,nullptr);
        ctx->Dispatch(1,1,1);
        ctx->CSSetUnorderedAccessViews(0,2,none,nullptr);
        ctx->CopyResource(read.Get(),dst.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        const UINT *v=(UINT*)m.pData;
        printf("QA715 fmt=%u texels=%08x,%08x,%08x,%08x\n",(UINT)fmt,v[0],v[1],v[2],v[3]);
        for(UINT i=0;i<4;i++)if(v[i]!=(fl?want[i]:si?ints[3-i]-7u:(ints[3-i]^0x12345678u)))failures++;
        ctx->Unmap(read.Get(),0);
    }
    printf("QA715 level=%x checks=12 failures=%u skipped=0\n",level,failures);
    return failures?1:0;
}
#endif
