#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>
#include <stdio.h>
#include <initializer_list>
using Microsoft::WRL::ComPtr;
int main() {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> base;
    ComPtr<ID3D11DeviceContext1> c;
    if (FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&base)) || FAILED(base.As(&c))) return 2;
    D3D11_BUFFER_DESC desc={};
    desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    unsigned checks=0, failures=0;
    for(UINT size: {16u,240u,256u,272u,512u,65536u,131072u}) {
        desc.ByteWidth=size;
        ComPtr<ID3D11Buffer> buf;
        if(FAILED(dev->CreateBuffer(&desc,nullptr,&buf)))return 3;
        ID3D11Buffer *b=buf.Get(), *nil=nullptr;
        for(UINT slot: {0u,13u}) {
            auto test=[&](const char *stage, auto set, auto set1, auto get1){
                auto probe=[&](const char *name, ID3D11Buffer *expected, UINT first, UINT count){
                    UINT o=99,n=99;
                    ComPtr<ID3D11Buffer> got;
                    (c.Get()->*get1)(slot,1,&got,&o,&n);
                    ++checks;
                    if(got.Get()!=expected || o!=first || n!=count) {
                        ++failures;
                        printf("FAIL692 %s slot=%u size=%u %s match=%d range=%u/%u expected=%u/%u\n",
                               stage,slot,size,name,got.Get()==expected,o,n,first,count);
                    }
                };
                c->ClearState();
                probe("initial",nullptr,0,4096);
                (c.Get()->*set)(slot,1,&b);
                probe("legacy",b,0,4096);
                (c.Get()->*set1)(slot,1,&b,nullptr,nullptr);
                probe("set1",b,0,4096);
                UINT start=16,num=16;
                (c.Get()->*set1)(slot,1,&b,&start,&num);
                probe("setoff",b,16,16);
                (c.Get()->*set1)(slot,1,&nil,&start,&num);
                probe("niloff",nullptr,0,4096);
                num=0;
                (c.Get()->*set1)(slot,1,&b,&start,&num);
                probe("zero",b,16,0);
            };
#define STAGE(S) test(#S,&ID3D11DeviceContext::S##SetConstantBuffers, \
                      &ID3D11DeviceContext1::S##SetConstantBuffers1, \
                      &ID3D11DeviceContext1::S##GetConstantBuffers1)
            STAGE(VS); STAGE(HS); STAGE(DS); STAGE(GS); STAGE(PS); STAGE(CS);
#undef STAGE
        }
    }
    printf("QA692 checks=%u failures=%u\n",checks,failures);
    return failures?1:0;
}
