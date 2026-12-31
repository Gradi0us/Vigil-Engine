#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <cstdio>
template<class T> static bool query(T* obj,const char* tag) {
    ID3D12ProtectedResourceSession* s=reinterpret_cast<ID3D12ProtectedResourceSession*>(1);
    HRESULT hr=obj->GetProtectedResourceSession(IID_PPV_ARGS(&s));
    std::printf("QA645 %s hr=%08lx null=%d\n",tag,(unsigned long)hr,s==nullptr);
    return hr==DXGI_ERROR_NOT_FOUND&&!s;
}
int main(){
    ID3D12Device5* d=nullptr;
    HRESULT hr=D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d));
    if(FAILED(hr)){std::printf("QA645 create=%08lx\n",(unsigned long)hr); return 1;}
    UINT n=~0u;
    hr=d->EnumerateMetaCommands(&n,nullptr);
    bool ok=hr==S_OK&&n!=~0u;
    std::printf("QA645 enumerate hr=%08lx updated=%d\n",(unsigned long)hr,n!=~0u);
    D3D12_HEAP_DESC h={};
    h.SizeInBytes=65536; h.Properties.Type=D3D12_HEAP_TYPE_DEFAULT;
    h.Properties.CreationNodeMask=h.Properties.VisibleNodeMask=1;
    h.Flags=D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    ID3D12Heap1* heap=nullptr;
    hr=d->CreateHeap(&h,IID_PPV_ARGS(&heap));
    if(FAILED(hr)){std::printf("QA645 heap=%08lx\n",(unsigned long)hr); d->Release(); return 1;}
    ok=query(heap,"heap")&&ok;
    D3D12_RESOURCE_DESC r={};
    r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; r.Width=256;
    r.Height=r.SampleDesc.Count=1; r.DepthOrArraySize=r.MipLevels=1;
    r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource1* res=nullptr;
    hr=d->CreatePlacedResource(heap,0,&r,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&res));
    if(FAILED(hr)){std::printf("QA645 resource=%08lx\n",(unsigned long)hr); ok=false;}
    else {ok=query(res,"resource")&&ok; res->Release();}
    heap->Release();d->Release();return !ok;
}
