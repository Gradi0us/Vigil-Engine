#ifdef _WIN32
#ifdef TEST_DXGI
#define COBJMACROS
#endif
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef TEST_DXGI
#include <d3d11.h>
#include <dxgi.h>

static void check_dxgi(HWND window, UINT w, UINT h, int on) {
    IDXGIFactory *factory;
    IDXGIAdapter *adapter;
    IDXGIOutput *output;
    assert(CreateDXGIFactory(&IID_IDXGIFactory, (void **)&factory) == S_OK);
    assert(IDXGIFactory_EnumAdapters(factory, 0, &adapter) == S_OK);
    assert(IDXGIAdapter_EnumOutputs(adapter, 0, &output) == S_OK);
    DXGI_MODE_DESC list[32], closest, want = {
        .Width = 1280, .Height = 720, .Format = DXGI_FORMAT_R8G8B8A8_UNORM
    };
    UINT n = 32, large = 0;
    assert(IDXGIOutput_GetDisplayModeList(output, want.Format, 0, &n, list) == S_OK && n);
    for (UINT i = 0; i < n; i++) large += list[i].Width > w || list[i].Height > h;
    assert(on ? !large : large > 0);
    assert(IDXGIOutput_FindClosestMatchingMode(output, &want, &closest, NULL) == S_OK);
    if (on) {
        assert(closest.Width <= w && closest.Height <= h && closest.Width*9 == closest.Height*16);
    } else assert(closest.Width == 1280 && closest.Height == 720);
    ID3D11Device *device;
    assert(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0,
        D3D11_SDK_VERSION, &device, NULL, NULL) == S_OK);
    DXGI_SWAP_CHAIN_DESC desc = { .BufferDesc = want, .SampleDesc = { 1, 0 },
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 1,
        .OutputWindow = window, .Windowed = TRUE, .Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH };
    IDXGISwapChain *chain;
    assert(IDXGIFactory_CreateSwapChain(factory, (IUnknown *)device, &desc, &chain) == S_OK);
    HRESULT target = IDXGISwapChain_ResizeTarget(chain, &want);
    HRESULT full = IDXGISwapChain_SetFullscreenState(chain, TRUE, NULL);
    assert(on ? FAILED(target) && FAILED(full) : target == S_OK && full == S_OK);
    if (!on) assert(IDXGISwapChain_SetFullscreenState(chain, FALSE, NULL) == S_OK);
    assert(GetSystemMetrics(SM_CXSCREEN) == (int)w && GetSystemMetrics(SM_CYSCREEN) == (int)h);
    IDXGISwapChain_Release(chain);
    ID3D11Device_Release(device);
    IDXGIOutput_Release(output);
    IDXGIAdapter_Release(adapter);
    IDXGIFactory_Release(factory);
}
#endif

int main(int argc, char **argv) {
    assert(argc == 3 || argc == 4);
    int w = atoi(argv[1]), h = atoi(argv[2]);
    assert(GetSystemMetrics(SM_CXSCREEN) == w && GetSystemMetrics(SM_CYSCREEN) == h);
    DEVMODEW m = { .dmSize = sizeof(m) };
    assert(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &m));
    assert(m.dmPelsWidth == (DWORD)w && m.dmPelsHeight == (DWORD)h);
    int found = 0, large = 0, wide = 0, native = 0;
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &m); i++) {
        if (m.dmPelsWidth > (DWORD)w || m.dmPelsHeight > (DWORD)h) large++;
        if (m.dmPelsWidth * 9 == m.dmPelsHeight * 16) wide++;
        if (labs((long)m.dmPelsWidth*h - (long)m.dmPelsHeight*w) <= w+h) native++;
        if (m.dmPelsWidth == (DWORD)w && m.dmPelsHeight == (DWORD)h) found++;
    }
    assert(found);
    if (argc == 4) {
        int on = atoi(argv[3]);
        assert(on ? (!large && wide >= 3 && native >= 3) : large > 0);
        m.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        m.dmPelsWidth = 1280; m.dmPelsHeight = 720;
        assert(ChangeDisplaySettingsW(&m, CDS_TEST) == (on ? DISP_CHANGE_BADMODE : DISP_CHANGE_SUCCESSFUL));
        if (on) {
            assert(ChangeDisplaySettingsW(&m, 0) == DISP_CHANGE_BADMODE);
            assert(GetSystemMetrics(SM_CXSCREEN) == w && GetSystemMetrics(SM_CYSCREEN) == h);
        }
    }
    HWND window = CreateWindowW(L"STATIC", L"Optics", WS_POPUP | WS_VISIBLE,
                                0, 0, w, h, NULL, NULL, GetModuleHandleW(NULL), NULL);
    RECT r;
    assert(window && GetClientRect(window, &r));
    assert(!r.left && !r.top && r.right == w && r.bottom == h);
    for (int i = 0; i < 4; i++) {
        int x = i&1 ? w-1 : 0, y = i&2 ? h-1 : 0;
        POINT p;
        assert(SetCursorPos(x,y) && GetCursorPos(&p) && ScreenToClient(window,&p));
        assert(labs(p.x-x) <= 1 && labs(p.y-y) <= 1);
    }
#ifdef TEST_DXGI
    if (argc == 4) check_dxgi(window, w, h, atoi(argv[3]));
#endif
    DestroyWindow(window);
    printf("OK %dx%d\n", w, h);
    return 0;
}
#else
#include "../toi_uu.h"
#include "../picture.h"
#include <assert.h>
#include <math.h>

// ScreenView trừ viền, Android nhân tọa độ chuẩn hóa với cỡ màn hình ảo.
static int point(int x, int left, int width, int virtual_width) {
    float u = (float)(x-left)/width;
    int p = (int)(u*virtual_width);
    return p < 0 ? 0 : p >= virtual_width ? virtual_width-1 : p;
}

static void sizes(void) {
    int ratios[] = {50,55,67,75,85,100};
    int widths[] = {960,1056,1286,1440,1632,1920};
    int heights[] = {540,594,724,810,918,1080};
    for (int i = 0; i < 6; i++) {
        int p = ratios[i], w = optics_size(1920,4,p), h = optics_size(1080,4,p);
        assert(optics_ratio(p) && w == widths[i] && h == heights[i]);
        assert(optics_size(1921,0,p) == 1921 && optics_size(1081,1,p) == 1081);
        for (int j = 0; j < 4; j++) {
            int x = j&1 ? 1919 : 0, y = j&2 ? 1079 : 0;
            assert(point(120+x,120,1920,w) == (x ? w-1 : 0));
            assert(point(80+y,80,1080,h) == (y ? h-1 : 0));
        }
        assert(point(0,120,1920,w) == 0 && point(2050,120,1920,w) == w-1);
        for (int x = 0; x < 1920; x++)
            assert(fabs(point(x+120,120,1920,w) - ((x+.5)*w/1920-.5)) <= 1);
    }
    assert(optics_size(1,5,50) == 2 && !optics_ratio(66));
}

static void frames(OpticsAuto *a, int n, double ms) {
    for (int i = 0; i < n; i++) optics_frame(a, ms, false, false);
}
int main(void) {
    sizes();
    Picture p = picture_fit(1280,720,2800,1260,FRAME_FIT);
    assert(p.x == 280 && p.y == 0 && p.w == 2240 && p.h == 1260);
    for (int i = 0; i < 4; i++) {
        float x = (i & 1 ? 2519.f : 280.f)/2800;
        float y = (i & 2 ? 1259.f : 0.f)/1260;
        assert(picture_axis(x,p.width,p.x,p.w,1280) == (i & 1 ? 1279 : 0));
        assert(picture_axis(y,p.height,p.y,p.h,720) == (i & 2 ? 719 : 0));
    }
    assert(picture_axis(0,p.width,p.x,p.w,1280) == 0);
    assert(picture_axis(1,p.width,p.x,p.w,1280) == 1279);
    assert(picture_fit(1280,720,2800,1260,FRAME_STRETCH).w == 2800);
    assert(picture_fit(1600,720,2800,1260,FRAME_16_9).x == 280);
    assert(picture_fit(1600,720,1920,1080,FRAME_FIT).y == 108);
    OpticsAuto a;
    optics_calibrate(&a,85,60,false,20,67,13);
    frames(&a,960,20);
    assert(a.ratio == 100);
    optics_calibrate(&a,85,60,true,20,67,20);
    assert(!a.calibrated && a.ratio == 100);
    optics_calibrate(&a,85,60,true,20,67,13);
    for (int i = 0; i < 100; i++) {
        frames(&a,120,i%2 ? 10 : 19);
        assert(a.ratio == 85 && a.filter == 4);
    }
    for (int i = 0; i < 240; i++) optics_frame(&a, 25, true, false);
    assert(!a.count && !a.hot);
    frames(&a,120,19);
    optics_frame(&a,19,false,true);
    frames(&a,119,19);
    assert(!a.hot && a.filter == 4);
    frames(&a,240,19);
    assert(a.filter == 3 && a.ratio == 85);
    frames(&a,239,19);
    assert(a.ratio == 85);
    frames(&a,1,19);
    assert(a.ratio == 75);
    frames(&a,479,10);
    assert(a.ratio == 75);
    frames(&a,1,10);
    assert(a.ratio == 85);
    frames(&a,960,10);
    assert(a.ratio == 85 && a.filter == 4);
    frames(&a,1,NAN);
    assert(a.ratio == 100 && !a.calibrated);
    puts("ĐẠT sáu cỡ, bốn góc và Tự động");
}
#endif
