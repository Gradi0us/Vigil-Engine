#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <stdio.h>
#define TRY(call) do{HRESULT hr=(call); if(FAILED(hr)){printf("FAIL line=%d hr=%08lx\n",__LINE__,hr);return 1;}}while(0)
int main(){
 HWND h=CreateWindowW(L"STATIC",L"Composition",WS_POPUP|WS_VISIBLE,0,0,640,360,NULL,NULL,NULL,NULL);
 if(!h)return 2;
 ID3D11Device *d;ID3D11DeviceContext *ctx;IDXGIDevice *dx;IDXGIFactory2 *f;IDXGIAdapter *a;
 TRY(D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,D3D11_CREATE_DEVICE_BGRA_SUPPORT,NULL,0,7,&d,NULL,&ctx));
 TRY(d->QueryInterface(IID_PPV_ARGS(&dx)));TRY(dx->GetAdapter(&a));TRY(a->GetParent(IID_PPV_ARGS(&f)));
 DXGI_SWAP_CHAIN_DESC1 desc={640,360,DXGI_FORMAT_B8G8R8A8_UNORM,FALSE,{1,0},DXGI_USAGE_RENDER_TARGET_OUTPUT,2,DXGI_SCALING_STRETCH,DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL,DXGI_ALPHA_MODE_PREMULTIPLIED,0};
 IDXGISwapChain1 *sc;TRY(f->CreateSwapChainForComposition(d,&desc,NULL,&sc));
 ID3D11Texture2D *tex;ID3D11RenderTargetView *rt;
 TRY(sc->GetBuffer(0,IID_PPV_ARGS(&tex)));TRY(d->CreateRenderTargetView(tex,NULL,&rt));
 IDCompositionDevice *dc;IDCompositionTarget *target;IDCompositionVisual *vis;
 TRY(DCompositionCreateDevice(dx,IID_PPV_ARGS(&dc)));TRY(dc->CreateTargetForHwnd(h,TRUE,&target));TRY(dc->CreateVisual(&vis));
 const float color[]={0.05f,0.8f,0.3f,1};ctx->ClearRenderTargetView(rt,color);
 HRESULT hr=sc->Present(0,0);printf("precommit %08lx\n",hr);Sleep(200);
 TRY(vis->SetContent(sc));TRY(target->SetRoot(vis));TRY(dc->Commit());
 for(int i=0;i<70;i++){MSG msg;while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE))DispatchMessageW(&msg);Sleep(100);}
 return hr==S_OK?0:3;
}
