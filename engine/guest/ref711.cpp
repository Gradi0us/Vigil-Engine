// Native generator, then identical standalone DXBC probe on Windows and Vigil.
#include <windows.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#ifdef GENERATE711
#include <d3dcompiler.h>
static bool shader(const char *name,const char *target,const char *src) {
    ComPtr<ID3DBlob> blob,error;
    const D3D_SHADER_MACRO macros[]={
#ifdef INSTANCES
        {"INSTANCES","1"},
#endif
        {nullptr,nullptr}};
    if(FAILED(D3DCompile(src,strlen(src),nullptr,macros,nullptr,"main",target,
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
    char code[16000];size_t off=0;
    for(unsigned j=0;j<64;j++)off+=sprintf_s(code+off,sizeof(code)-off,"RWByteAddressBuffer u%u:register(u%u);\n",j,j);
    off+=sprintf_s(code+off,sizeof(code)-off,"[numthreads(1,1,1)] void main(){\n");
    for(unsigned j=0;j<64;j++)off+=sprintf_s(code+off,sizeof(code)-off,"u%u.Store(0,3*u%u.Load(0)+%u);\n",j,j,j+1);
    sprintf_s(code+off,sizeof(code)-off,"}\n");
    return !(shader("many","cs_5_0",code) &&
        shader("ping","cs_5_0",R"(
            Texture2D<uint> src:register(t0);
            RWTexture2D<uint> dst:register(u63);
            [numthreads(1,1,1)] void main(){dst[uint2(0,0)]=src.Load(int3(0,0,0))+17;}
        )"));
}
#else
#include <d3d11.h>
#include <shader711.h>
#define TRY(x) do{HRESULT h=(x);if(FAILED(h)){printf("FAIL711 line=%d hr=%08lx\n",__LINE__,h);return 2;}}while(0)
static UINT checks,failed;
static void test(UINT got,UINT want,UINT pass,UINT slot){
    checks++;
    if(got!=want){
        if(failed<10)printf("FAIL711 pass=%u slot=%u got=%u expected=%u\n",pass,slot,got,want);
        failed++;
    }
}
int main(){
    ComPtr<ID3D11Device> d; ComPtr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_1,D3D_FEATURE_LEVEL_11_0},level;
    TRY(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,levels,2,D3D11_SDK_VERSION,&d,&level,&c));
    ComPtr<ID3D11ComputeShader> cs,alias;
    TRY(d->CreateComputeShader(many,sizeof many,nullptr,&cs));
    TRY(d->CreateComputeShader(ping,sizeof ping,nullptr,&alias));
    c->CSSetShader(cs.Get(),nullptr,0);
    ComPtr<ID3D11Buffer> b[64],read;
    ComPtr<ID3D11UnorderedAccessView> u[64];
    ID3D11UnorderedAccessView *bound[64]={},*none[64]={},*got[64]={};
    UINT val[64]={};
    D3D11_BUFFER_DESC bd={16,D3D11_USAGE_DEFAULT,D3D11_BIND_UNORDERED_ACCESS,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud={};
    ud.Format=DXGI_FORMAT_R32_TYPELESS;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=4;ud.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    for(UINT j=0;j<64;j++){
        UINT init[]={val[j]=j+103,0x1212,0x3434,0x5656};
        D3D11_SUBRESOURCE_DATA data={init,0,0};
        TRY(d->CreateBuffer(&bd,&data,&b[j]));
        TRY(d->CreateUnorderedAccessView(b[j].Get(),&ud,&u[j]));
        bound[j]=u[j].Get();
    }
    bd={64*16,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    TRY(d->CreateBuffer(&bd,nullptr,&read));
    UINT sizes[]={1,8,9,32,63,64,64};
    for(UINT pass=0;pass<7;pass++){
        UINT n=sizes[pass];
        if(pass==6)for(UINT j=0;j<64;j++)bound[j]=u[63-j].Get();
        c->CSSetUnorderedAccessViews(0,n,bound,nullptr);
        c->CSGetUnorderedAccessViews(0,64,got);
        for(UINT j=0;j<64;j++){
            test(got[j]==(j<n?bound[j]:nullptr),1,pass,j);
            if(got[j])got[j]->Release();
        }
        c->Dispatch(1,1,1);
        for(UINT j=0;j<n;j++)val[j]=3*val[j]+(pass==6?64-j:j+1);
        if(pass<5)continue;
        for(UINT j=0;j<64;j++){
            c->CopySubresourceRegion(read.Get(),0,16*j,0,0,b[j].Get(),0,nullptr);
        }
        D3D11_MAPPED_SUBRESOURCE m={};
        TRY(c->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        const UINT *x=(UINT*)m.pData;
        for(UINT j=0;j<64;j++){
            test(x[4*j],val[j],pass,j);
            test(x[4*j+1],0x1212,pass,j);
            test(x[4*j+2],0x3434,pass,j);
            test(x[4*j+3],0x5656,pass,j);
        }
        c->Unmap(read.Get(),0);
        printf("QA711 slotpass=%u slots=%u failed=%u\n",pass,n,failed);
    }
    c->CSSetUnorderedAccessViews(0,64,none,nullptr);
    D3D11_TEXTURE2D_DESC td={2,2,2,1,DXGI_FORMAT_R32_UINT,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,0,0};
    UINT source[]={101,202,303,404},zero=0;
    D3D11_SUBRESOURCE_DATA init[]={{source,8,16},{&zero,4,4}};
    ComPtr<ID3D11Texture2D> tex,copy;
    TRY(d->CreateTexture2D(&td,init,&tex));
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    TRY(d->CreateTexture2D(&td,nullptr,&copy));
    ComPtr<ID3D11ShaderResourceView> srv[2];
    ComPtr<ID3D11UnorderedAccessView> dst[2];
    for(UINT j=0;j<2;j++){
        D3D11_SHADER_RESOURCE_VIEW_DESC sd={};
        sd.Format=td.Format;sd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;sd.Texture2D={j,1};
        TRY(d->CreateShaderResourceView(tex.Get(),&sd,&srv[j]));
        ud={};ud.Format=td.Format;ud.ViewDimension=D3D11_UAV_DIMENSION_TEXTURE2D;ud.Texture2D.MipSlice=j;
        TRY(d->CreateUnorderedAccessView(tex.Get(),&ud,&dst[j]));
    }
    c->CSSetShader(alias.Get(),nullptr,0);
    for(UINT j=0;j<8;j++){
        UINT src=j%2,target=1-src;
        c->CSSetUnorderedAccessViews(63,1,dst[target].GetAddressOf(),nullptr);
        c->CSSetShaderResources(0,1,srv[target].GetAddressOf());
        ID3D11ShaderResourceView *actual=nullptr;
        c->CSGetShaderResources(0,1,&actual);
        test(actual==nullptr,1,10,j);
        if(actual)actual->Release();
        c->CSSetShaderResources(0,1,srv[src].GetAddressOf());
        c->CSGetShaderResources(0,1,&actual);
        test(actual==srv[src].Get(),1,11,j);
        if(actual)actual->Release();
        c->Dispatch(1,1,1);
    }
    c->CSSetUnorderedAccessViews(63,1,none,nullptr);
    ID3D11ShaderResourceView *unbound=nullptr;
    c->CSSetShaderResources(0,1,&unbound);
    c->CopyResource(copy.Get(),tex.Get());
    for(UINT j=0;j<2;j++){
        D3D11_MAPPED_SUBRESOURCE m={};TRY(c->Map(copy.Get(),j,D3D11_MAP_READ,0,&m));
        UINT x=*(UINT*)m.pData;
        c->Unmap(copy.Get(),j);
        test(x,101+17*(8-j),12,j);
        printf("QA711 mip=%u value=%u\n",j,x);
    }
    printf("QA711 level=%x checks=%u failures=%u blocked=0\n",level,checks,failed);
    return failed?1:0;
}
#endif
