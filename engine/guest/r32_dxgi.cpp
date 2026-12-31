// MSVC x64: cl /W4 /WX /MT /O2 /EHsc r32_dxgi.cpp d3d11.lib user32.lib
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>
#include <stdio.h>
using Microsoft::WRL::ComPtr;

#define TRY(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) { \
    printf("R32_DXGI line=%d hr=%08lx\n", __LINE__, hr_); return 2; } } while (0)

static int exercise(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC d = {};
    d.BufferDesc.Width = 320;
    d.BufferDesc.Height = 180;
    d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.OutputWindow = hwnd;
    d.Windowed = TRUE;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    TRY(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &d, &chain, &device, nullptr, &context));

    const struct { DXGI_FORMAT format; UINT flags; } invalid[] = {
        { DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 0 },
        { DXGI_FORMAT_R8G8B8A8_TYPELESS, 0 },
        { DXGI_FORMAT_D32_FLOAT, 0 },
        { DXGI_FORMAT_BC1_UNORM, 0 },
        { DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING },
    };
    UINT failures = 0;
    for (const auto &test : invalid) {
        HRESULT hr = chain->ResizeBuffers(3, 256, 144, test.format, test.flags);
        DXGI_SWAP_CHAIN_DESC got = {};
        TRY(chain->GetDesc(&got));
        bool intact = got.BufferDesc.Format == d.BufferDesc.Format && got.BufferCount == 2 &&
            got.BufferDesc.Width == 320 && got.BufferDesc.Height == 180 && got.Flags == 0;
        printf("R32_DXGI format=%u flags=%u hr=%08lx intact=%d\n",
               unsigned(test.format), test.flags, hr, int(intact));
        failures += hr != E_INVALIDARG || !intact;
    }
    // No application references to the back buffer during ResizeBuffers.
    for (UINT pass = 0; pass < 2; ++pass) {
        if (pass) TRY(chain->ResizeBuffers(0, 256, 144, DXGI_FORMAT_UNKNOWN, 0));
        ComPtr<ID3D11Texture2D> back;
        TRY(chain->GetBuffer(0, IID_PPV_ARGS(&back)));
        D3D11_TEXTURE2D_DESC texture = {};
        back->GetDesc(&texture);
        failures += texture.Width != (pass ? 256u : 320u) || texture.Height != (pass ? 144u : 180u) ||
                    texture.Format != d.BufferDesc.Format;
        ComPtr<ID3D11RenderTargetView> view;
        TRY(device->CreateRenderTargetView(back.Get(), nullptr, &view));
        const float color[] = { 0.125f, 0.25f, 0.75f, 1.f };
        context->ClearRenderTargetView(view.Get(), color);
        HRESULT hr = chain->Present(0, 0);
        printf("R32_DXGI pass=%u size=%ux%u present=%08lx\n", pass, texture.Width, texture.Height, hr);
        failures += hr != S_OK;
        context->Flush();
    }
    printf("R32_DXGI checks=%u failures=%u\n", unsigned(_countof(invalid)) + 4, failures);
    return failures ? 1 : 0;
}

int main() {
    HWND hwnd = CreateWindowW(L"STATIC", L"DXGI resize", WS_POPUP | WS_VISIBLE,
        0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return 3;
    int result = exercise(hwnd);
    DestroyWindow(hwnd);
    return result;
}
