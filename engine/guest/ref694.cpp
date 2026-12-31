// Diagnostic for a partial runtime: do not infer feature level from this result.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE694
#include <d3dcompiler.h>
#include <string>
int main(){
    std::string src;
    for(int i=0;i<64;++i) src+="RWByteAddressBuffer b"+std::to_string(i)+":register(u"+std::to_string(i)+");\n";
    src+="[numthreads(8,1,1)] void main(){\n";
    for(int i=0;i<64;++i) src+="b"+std::to_string(i)+".InterlockedAdd(0,"+std::to_string(i+1)+"u);\n";
    src+="}";
    ComPtr<ID3DBlob> code,err;
    if(FAILED(D3DCompile(src.data(),src.size(),nullptr,nullptr,nullptr,"main","cs_5_0",0,0,&code,&err))){
        if(err)fprintf(stderr,"%s",(char*)err->GetBufferPointer());
        return 1;
    }
    puts("static const unsigned char cs[]={");
    for(size_t i=0;i<code->GetBufferSize();i++)
        printf("%u,%s",((BYTE*)code->GetBufferPointer())[i],i%32==31?"\n":"");
    puts("};");
}
#else
#include <d3d11_1.h>
#include <shader694.h>
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL694 line=%d hr=%08lx\n",__LINE__,h);return 1;}}while(0)
int main(){
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c));
    ComPtr<ID3D11ComputeShader> shader;
    TRY(d->CreateComputeShader(cs,sizeof(cs),nullptr,&shader));
    ComPtr<ID3D11Buffer> b[64],read;
    ComPtr<ID3D11UnorderedAccessView> u[64];
    ID3D11UnorderedAccessView *views[64]={};
    D3D11_BUFFER_DESC bd={16,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=4;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    for(UINT i=0;i<64;i++){
        UINT data[]={i,0xfacefeed,0,0};
        D3D11_SUBRESOURCE_DATA init={data,0,0};
        TRY(d->CreateBuffer(&bd,&init,&b[i]));
        TRY(d->CreateUnorderedAccessView(b[i].Get(),&ud,&u[i]));
        views[i]=u[i].Get();
    }
    bd.ByteWidth=16*64;bd.Usage=D3D11_USAGE_STAGING;bd.BindFlags=bd.MiscFlags=0;bd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(d->CreateBuffer(&bd,nullptr,&read));
    c->CSSetShader(shader.Get(),nullptr,0);
    c->CSSetUnorderedAccessViews(0,64,views,nullptr);
    c->Dispatch(1,1,1);
    c->ClearState();
    for(UINT i=0;i<64;++i)c->CopySubresourceRegion(read.Get(),0,16*i,0,0,b[i].Get(),0,nullptr);
    D3D11_MAPPED_SUBRESOURCE m={};
    TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
    UINT fail=0;
    for(UINT i=0;i<64;++i){
        UINT *v=(UINT*)m.pData+4*i;
        if(v[0]!=i+8*(i+1)||v[1]!=0xfacefeed||v[2]||v[3]){
            printf("FAIL694 slot=%u value=%u\n",i,v[0]);fail++;
        }
    }
    c->Unmap(read.Get(),0);
    printf("QA694 level=%x checks=64 failures=%u\n",level,fail);
    return fail?1:0;
}
#endif
