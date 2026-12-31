// tools/build_r40_d9.cmd <new-output-directory> builds this x64 probe.
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#define OK(call) do { HRESULT hr = (call); if (FAILED(hr)) { \
    printf("FAIL line=%d hr=%08lx %s\n", __LINE__, hr, #call); return false; } } while (0)

static unsigned checks, failures;
static void expect(const char *name, unsigned mode, unsigned slot, DWORD actual, DWORD wanted) {
    ++checks;
    if (actual == wanted) return;
    ++failures;
    printf("FAIL %s mode=%u slot=%u got=%lu want=%lu\n", name, mode, slot, actual, wanted);
}

static bool typed(IDirect3DDevice9 *dev, D3DSTATEBLOCKTYPE type) {
    ComPtr<IDirect3DStateBlock9> block;
    const DWORD slots[] = {0, 15, D3DDMAPSAMPLER, D3DVERTEXTEXTURESAMPLER0, D3DVERTEXTEXTURESAMPLER3};
    for (DWORD pass = 0; pass < 2; ++pass) {
        for (DWORD k : slots) {
            OK(dev->SetSamplerState(k, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP + pass));
            OK(dev->SetSamplerState(k, D3DSAMP_DMAPOFFSET, 3 + pass));
            OK(dev->SetSamplerState(k, D3DSAMP_ELEMENTINDEX, 6 + pass));
        }
        OK(dev->SetTextureStageState(0, D3DTSS_CONSTANT, 17 + pass));
        OK(dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 1 + pass));
        OK(dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1 + pass));
        if (!pass) OK(dev->CreateStateBlock(type, &block));
    }
    OK(block->Apply());
    DWORD x = 0;
    for (DWORD k : slots) {
        OK(dev->GetSamplerState(k, D3DSAMP_ADDRESSU, &x));
        expect("addressU", type, k, x, type == D3DSBT_VERTEXSTATE ? D3DTADDRESS_MIRROR : D3DTADDRESS_WRAP);
        OK(dev->GetSamplerState(k, D3DSAMP_DMAPOFFSET, &x));
        expect("dmapOffset", type, k, x, type == D3DSBT_ALL ? 3 : 4);
        OK(dev->GetSamplerState(k, D3DSAMP_ELEMENTINDEX, &x));
        expect("elementIndex", type, k, x, type == D3DSBT_VERTEXSTATE ? 7 : 6);
    }
    OK(dev->GetTextureStageState(0, D3DTSS_CONSTANT, &x));
    expect("constant", type, 0, x, 18);
    OK(dev->GetTextureStageState(0, D3DTSS_TEXCOORDINDEX, &x));
    expect("texCoordIndex", type, 0, x, 1);
    OK(dev->GetTextureStageState(0, D3DTSS_COLOROP, &x));
    expect("colorOp", type, 0, x, type == D3DSBT_VERTEXSTATE ? D3DTOP_SELECTARG2 : D3DTOP_SELECTARG1);
    return true;
}

static bool recorded(IDirect3DDevice9 *dev, unsigned mode) {
    // Slot order on the device is [2,13]. Only 13 is in this block.
    ComPtr<IDirect3DStateBlock9> block;
    D3DLIGHT9 light = {};
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Direction.z = 1;
    light.Diffuse.r = 0.125f;
    OK(dev->SetLight(2, &light));
    OK(dev->LightEnable(2, FALSE));
    OK(dev->SetLight(13, &light));
    OK(dev->LightEnable(13, FALSE));
    OK(dev->BeginStateBlock());
    light.Diffuse.r = 0.25f;
    if (mode & 1) OK(dev->SetLight(13, &light));
    if (mode & 2) OK(dev->LightEnable(13, FALSE));
    OK(dev->EndStateBlock(&block));

    light.Diffuse.r = 0.375f;
    OK(dev->SetLight(13, &light));
    OK(dev->LightEnable(13, TRUE));
    OK(block->Apply());
    BOOL on = FALSE;
    OK(dev->GetLight(13, &light));
    OK(dev->GetLightEnable(13, &on));
    expect("apply diffuse", mode, 13, light.Diffuse.r == ((mode & 1) ? 0.25f : 0.375f), 1);
    expect("apply enabled", mode, 13, on != FALSE, !(mode & 2));

    light.Diffuse.r = 0.5f;
    OK(dev->SetLight(13, &light));
    OK(dev->LightEnable(13, TRUE));
    OK(block->Capture());
    light.Diffuse.r = 0.625f;
    OK(dev->SetLight(13, &light));
    OK(dev->LightEnable(13, FALSE));
    light.Diffuse.r = 0.75f;
    OK(dev->SetLight(2, &light));
    OK(dev->LightEnable(2, TRUE));
    OK(block->Apply());
    OK(dev->GetLight(13, &light));
    OK(dev->GetLightEnable(13, &on));
    expect("capture diffuse", mode, 13, light.Diffuse.r == ((mode & 1) ? 0.5f : 0.625f), 1);
    expect("capture enabled", mode, 13, on != FALSE, (mode & 2) != 0);
    OK(dev->GetLight(2, &light));
    OK(dev->GetLightEnable(2, &on));
    expect("unrelated diffuse", mode, 2, light.Diffuse.r == 0.75f, 1);
    expect("unrelated enabled", mode, 2, on != FALSE, 1);
    return true;
}

static bool run(HWND window) {
    ComPtr<IDirect3D9> api;
    api.Attach(Direct3DCreate9(D3D_SDK_VERSION));
    if (!api) { puts("FAIL Direct3DCreate9"); return false; }
    D3DPRESENT_PARAMETERS pp = {};
    pp.Windowed = TRUE;
    pp.hDeviceWindow = window;
    pp.BackBufferWidth = pp.BackBufferHeight = 64;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    ComPtr<IDirect3DDevice9> dev;
    OK(api->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev));
    const D3DSTATEBLOCKTYPE types[] = {D3DSBT_ALL, D3DSBT_PIXELSTATE, D3DSBT_VERTEXSTATE};
    for (auto type : types) if (!typed(dev.Get(), type)) return false;
    for (unsigned mode = 1; mode <= 3; ++mode) if (!recorded(dev.Get(), mode)) return false;
    return !failures;
}

int main() {
    HWND window = CreateWindowA("STATIC", "R40 D3D9", WS_OVERLAPPEDWINDOW, 0, 0, 96, 96,
                                nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    if (!window) { printf("FAIL CreateWindowA error=%lu\n", GetLastError()); return 2; }
    bool pass = run(window);
    DestroyWindow(window);
    printf("R40_D9 %s checks=%u failures=%u\n", pass ? "PASS" : "FAIL", checks, failures);
    return pass ? 0 : 1;
}
