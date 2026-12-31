// AMD64 regression used with engine/tests/android_dxgi_cycle.c.
// Build with x86_64-w64-mingw32-gcc -O2 -static ... -ld3d11 -ldxguid -luser32.
#define COBJMACROS
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#define REQUIRE(hr) do { HRESULT code = (hr); if (FAILED(code)) { \
    printf("ERR line=%d hr=%08lx\n", __LINE__, code); fflush(stdout); return 2; } } while (0)
int main(void) {
    HWND window = CreateWindowA("STATIC", "DXGI surface cycle", WS_POPUP | WS_VISIBLE,
        0, 0, 640, 360, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window) return 4;
    DXGI_SWAP_CHAIN_DESC desc = {0};
    desc.BufferCount = 2;
    desc.BufferDesc.Width = 640;
    desc.BufferDesc.Height = 360;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.SampleDesc.Count = 1;
    desc.OutputWindow = window;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    IDXGISwapChain *swap = NULL;
    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *context = NULL;
    ID3D11Texture2D *back = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    REQUIRE(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
        NULL, 0, D3D11_SDK_VERSION, &desc, &swap, &dev, NULL, &context));
    REQUIRE(IDXGISwapChain_GetBuffer(swap, 0, &IID_ID3D11Texture2D, (void **)&back));
    REQUIRE(ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)back, NULL, &rtv));
    DWORD start = GetTickCount();
    int draws = 0, hidden = 0, recovered = 0, tests = 0, visible = 1;
    while (GetTickCount() - start < 18000) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (GetFileAttributesA("C:\\done.txt") != INVALID_FILE_ATTRIBUTES) break;
        if (!visible) {
            HRESULT h = IDXGISwapChain_Present(swap, 0, DXGI_PRESENT_TEST);
            REQUIRE(h);
            if (h == DXGI_STATUS_OCCLUDED) { tests++; Sleep(8); continue; }
        }
        FLOAT color[4] = { (draws & 1) ? 0.875f : 0.125f, 0.25f, 0.625f, 1.f };
        ID3D11DeviceContext_ClearRenderTargetView(context, rtv, color);
        HRESULT hr = IDXGISwapChain_Present(swap, 0, 0);
        REQUIRE(hr);
        if (hr == DXGI_STATUS_OCCLUDED) {
            if (visible) hidden++;
            visible = 0;
        } else {
            if (!visible) recovered++;
            visible = 1;
            draws++;
        }
        Sleep(8);
    }
    REQUIRE(ID3D11Device_GetDeviceRemovedReason(dev));
    printf("QA DXGI draws=%d hidden=%d recovered=%d test_hidden=%d\n", draws, hidden, recovered, tests);
    fflush(stdout);
    ID3D11RenderTargetView_Release(rtv);
    ID3D11Texture2D_Release(back);
    IDXGISwapChain_Release(swap);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(dev);
    DestroyWindow(window);
    return draws > 20 && hidden >= 3 && recovered == hidden && tests >= hidden ? 0 : 3;
}
