#include <windows.h>
#include <d3d11.h>
#include <stdio.h>

static bool check_buffer(ID3D11Device *dev, UINT bind, bool valid) {
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = 64;
    desc.BindFlags = bind;
    ID3D11Buffer *buffer = nullptr;
    HRESULT probe = dev->CreateBuffer(&desc, nullptr, nullptr);
    HRESULT create = dev->CreateBuffer(&desc, nullptr, &buffer);
    bool ok = probe == (valid ? S_FALSE : E_INVALIDARG) &&
              create == (valid ? S_OK : E_INVALIDARG) && (buffer != nullptr) == valid;
    if (buffer) buffer->Release();
    printf("bind=%02x probe=%08lx create=%08lx %s\n", bind, (unsigned long)probe,
           (unsigned long)create, ok ? "PASS" : "FAIL");
    return ok;
}

int main() {
    const D3D_FEATURE_LEVEL requested = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL selected = {};
    ID3D11Device *dev = nullptr;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        &requested, 1, D3D11_SDK_VERSION, &dev, &selected, nullptr);
    if (hr != S_OK || !dev || selected != requested) {
        printf("FL11_0 device failed hr=%08lx selected=%x\n", (unsigned long)hr, selected);
        if (dev) dev->Release();
        return 1;
    }
    bool ok = check_buffer(dev, D3D11_BIND_DEPTH_STENCIL, false);
    ok &= check_buffer(dev, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, false);
    ok &= check_buffer(dev, D3D11_BIND_SHADER_RESOURCE, true);
    dev->Release();
    return ok ? 0 : 1;
}
