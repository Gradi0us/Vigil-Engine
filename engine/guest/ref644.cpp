#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <cstdio>
using Microsoft::WRL::ComPtr;
int main(){
 ComPtr<ID3D11Device> dev;
 ComPtr<ID3D11Device4> d;
 if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,nullptr))||FAILED(dev.As(&d)))return 2;
 HANDLE e=CreateEventW(nullptr,TRUE,FALSE,nullptr);
 if(!e)return 3;
 HANDLE f=CreateEventW(nullptr,TRUE,FALSE,nullptr); if(!f)return 4; DWORD a=0,b=0,c=99;
 HRESULT ha=d->RegisterDeviceRemovedEvent(e,&a),hb=d->RegisterDeviceRemovedEvent(f,&b);
 printf("QA644 reg=%08lx,%08lx unique=%d pending=%d\n",ha,hb,a!=b,WaitForSingleObject(e,0)==WAIT_TIMEOUT);
 DWORD dup=99; HRESULT hd=d->RegisterDeviceRemovedEvent(e,&dup);
 printf("QA644 duplicate=%08lx updated=%d\n",hd,dup!=99);
 if(SUCCEEDED(hd))d->UnregisterDeviceRemoved(dup);
 if(SUCCEEDED(ha))d->UnregisterDeviceRemoved(a);
 DWORD again=0;HRESULT hr=d->RegisterDeviceRemovedEvent(e,&again);
 printf("QA644 rearm=%08lx\n",hr);
 if(SUCCEEDED(hr))d->UnregisterDeviceRemoved(again);
 if(SUCCEEDED(hb))d->UnregisterDeviceRemoved(b);
 HRESULT hc=d->RegisterDeviceRemovedEvent(nullptr,&c);
 printf("QA644 null=%08lx updated=%d\n",hc,c!=99);
 if(SUCCEEDED(hc))d->UnregisterDeviceRemoved(c);
 CloseHandle(e); CloseHandle(f);
 return 0;
}
