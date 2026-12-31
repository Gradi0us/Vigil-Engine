// x86_64-w64-mingw32-g++ -O2 -static r32_vk.cpp -ld3d11 -luuid -o r32_vk.exe
#include <windows.h>
#include <d3d11_1.h>
#include <stdio.h>
#include <stdint.h>

static bool copy_texture(ID3D11Device *dev, ID3D11DeviceContext1 *ctx) {
    enum { width = 67, height = 37, pitch = 73 };
    uint32_t pixels[height][pitch];
    for (UINT y = 0; y < height; y++)
        for (UINT x = 0; x < pitch; x++)
            pixels[y][x] = 0xff000000u | (x << 16) | (y << 8) | (x ^ y);

    D3D11_TEXTURE2D_DESC d = {};
    d.Width = width;
    d.Height = height;
    d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ID3D11Texture2D *src = nullptr, *dst = nullptr, *readback = nullptr;
    ID3D11RenderTargetView *rtv = nullptr;
    HRESULT hr = dev->CreateTexture2D(&d, nullptr, &src);
    if (SUCCEEDED(hr)) hr = dev->CreateTexture2D(&d, nullptr, &dst);
    if (SUCCEEDED(hr)) hr = dev->CreateRenderTargetView(dst, nullptr, &rtv);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(hr)) hr = dev->CreateTexture2D(&d, nullptr, &readback);
    unsigned mismatches = 0;
    if (SUCCEEDED(hr)) {
        const float zero[4] = {};
        const D3D11_BOX rect = { 7, 3, 0, 60, 32, 1 };
        ctx->ClearRenderTargetView(rtv, zero);
        ctx->UpdateSubresource1(src, 0, nullptr, pixels, sizeof pixels[0], sizeof pixels, 0);
        ctx->CopySubresourceRegion1(dst, 0, 5, 6, 0, src, 0, &rect, 0);
        ctx->CopyResource(readback, dst);
        D3D11_MAPPED_SUBRESOURCE m = {};
        hr = ctx->Map(readback, 0, D3D11_MAP_READ, 0, &m);
        if (SUCCEEDED(hr)) {
            if (!m.pData || m.RowPitch < width * sizeof(uint32_t)) hr = E_FAIL;
            else for (UINT y = 0; y < height; y++) {
                const uint32_t *row = (const uint32_t *)((const BYTE *)m.pData + y * m.RowPitch);
                for (UINT x = 0; x < width; x++) {
                    const bool inside = x >= 5 && x < 58 && y >= 6 && y < 35;
                    const uint32_t expected = inside ? pixels[y - 3][x + 2] : 0;
                    if (row[x] != expected && !mismatches++)
                        printf("first mismatch (%u,%u) got=%08x expected=%08x\n", x, y, row[x], expected);
                }
            }
            ctx->Unmap(readback, 0);
        }
    }
    if (rtv) rtv->Release();
    if (readback) readback->Release();
    if (dst) dst->Release();
    if (src) src->Release();
    printf("r32_vk texture hr=%08lx mismatches=%u\n", (unsigned long)hr, mismatches);
    return SUCCEEDED(hr) && !mismatches;
}

int main() {
    ID3D11Device *dev = nullptr;
    ID3D11DeviceContext *ctx = nullptr;
    ID3D11DeviceContext1 *ctx1 = nullptr;
    D3D_FEATURE_LEVEL selected = {};
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        levels, 2, D3D11_SDK_VERSION, &dev, &selected, &ctx);
    if (SUCCEEDED(hr)) hr = ctx->QueryInterface(IID_PPV_ARGS(&ctx1));
    bool ok = SUCCEEDED(hr) && ctx1 && copy_texture(dev, ctx1);
    if (ctx1) ctx1->Release();
    if (ctx) ctx->Release();
    if (dev) dev->Release();
    printf("r32_vk feature=%04x device/context1=%08lx %s\n", selected, (unsigned long)hr, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
