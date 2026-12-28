#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#pragma comment(lib,"d3d11.lib")
int main() {
    DWORD modes[]={0,4,0x8000,1,0x10000,0x8001,0x10000};
    for(unsigned i=0;i<7;i++){
        BOOL ok=SetSearchPathMode(modes[i]);
        printf("CASE search.%u %lu\n",i,ok?0:GetLastError());
    }
    D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,(D3D_FEATURE_LEVEL)0x9800,(D3D_FEATURE_LEVEL)0x1234,(D3D_FEATURE_LEVEL)0};
    for(unsigned i=0;i<7;i++){
        D3D_FEATURE_LEVEL actual={};
        HRESULT hr=D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,0,i==4?NULL:levels+(i%4),i==5?0:1,i==6?0:7,NULL,&actual,NULL);
        printf("CASE init.%u %08lx\n",i,hr);
    }
    // Verify that the first supported requested level wins, including fallback lists.
    D3D_FEATURE_LEVEL ordered[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,D3D_FEATURE_LEVEL_9_3,D3D_FEATURE_LEVEL_9_2,D3D_FEATURE_LEVEL_9_1};
    for(unsigned i=0;i<6;i++){
        D3D_FEATURE_LEVEL chosen={};
        ID3D11Device *device=nullptr;
        HRESULT hr=D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,ordered+i,6-i,
            D3D11_SDK_VERSION,&device,&chosen,nullptr);
        printf("CASE level.%u %08lx-%x-%x\n",i,hr,chosen,device?device->GetFeatureLevel():0);
        if(device)device->Release();
    }
}
