#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <cstdio>

int main() {
    ID3D12Device5* dev = nullptr;
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev));
    if (FAILED(hr)) return 2;
    bool ok=true;
    const GUID id = {};
    for(unsigned i = 0; i < 3; ++i){
        UINT size=37, count=19;
        hr=dev->EnumerateMetaCommandParameters(id, static_cast<D3D12_META_COMMAND_PARAMETER_STAGE>(i), &size, &count, nullptr);
        ok &= hr==DXGI_ERROR_UNSUPPORTED && size==37 && count==19;
        std::printf("QA656 stage=%u hr=%08lx size=%u count=%u\n", i, (unsigned long)hr, size,count);
    }
    ID3D12MetaCommand* mc=reinterpret_cast<ID3D12MetaCommand*>(1);
    hr=dev->CreateMetaCommand(id, 1, nullptr, 0, IID_PPV_ARGS(&mc));
    std::printf("QA656 create hr=%08lx null=%u\n", (unsigned long)hr, unsigned(!mc));
    ok &= hr==DXGI_ERROR_UNSUPPORTED && mc==reinterpret_cast<ID3D12MetaCommand*>(1);
    if (SUCCEEDED(hr) && mc && mc!=reinterpret_cast<ID3D12MetaCommand*>(1)) mc->Release();
    dev->Release();
    return !ok;
}
