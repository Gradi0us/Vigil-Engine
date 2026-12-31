#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;
int main(){
 ComPtr<ID3D11Device> dev;ComPtr<IDXGIFactory2> factory;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,nullptr))||
 FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return 2;
 DXGI_SWAP_CHAIN_DESC1 d={};d.Width=160;d.Height=120;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
 d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;d.BufferCount=2;
 for(int effect=3;effect<=4;effect++){
 d.SwapEffect=(DXGI_SWAP_EFFECT)effect;
 IDXGISwapChain1* sc=nullptr;
 HRESULT hr=factory->CreateSwapChainForComposition(dev.Get(),&d,nullptr,&sc);
 printf("QA640 effect=%d hr=%08lx output=%d\n",effect,hr,sc!=nullptr);
 if(sc)sc->Release();
 }
 return 0;
}
