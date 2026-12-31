// Visible Win64 control for an Android Vigil session. No assets or network.
// x86_64-w64-mingw32-gcc -O2 -Wall -static client_present.c -o VigilPC.exe -ld3d11 -ldxguid -luser32 -lm
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

enum { WIDTH = 960, HEIGHT = 540, DURATION = 15000 };
static uint32_t pixels[HEIGHT][WIDTH];

// Five bits per row. The scene is drawn on the CPU and uploaded to the
// swap chain to isolate creation, upload and Present from shader compilation.
static const char glyphs[] = "VIGLPCDEMOX64WNSF.10";
static const uint8_t rows[][7] = {
    {17,17,17,17,10,10,4}, {14,4,4,4,4,4,14}, {15,16,16,23,17,17,15},
    {16,16,16,16,16,16,31}, {30,17,17,30,16,16,16}, {15,16,16,16,16,16,15},
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {17,27,21,21,17,17,17},
    {14,17,17,17,17,17,14}, {17,17,10,4,10,17,17}, {14,16,16,30,17,17,14},
    {2,6,10,18,31,2,2}, {17,17,17,21,21,27,17}, {17,25,25,21,19,19,17},
    {15,16,16,14,1,1,30}, {31,16,16,30,16,16,16}, {0,0,0,0,0,0,4}, {4,12,4,4,4,4,14},
    {14,17,19,21,25,17,14}
};
_Static_assert(sizeof glyphs - 1 == sizeof rows / sizeof *rows, "glyph count");

static void label(int x, int y, int scale, const char *s, uint32_t color) {
    for (; *s; ++s, x += 6 * scale) {
        const char *p = strchr(glyphs, *s);
        if (!p) continue;
        for (int j = 0; j < 7; ++j) {
            unsigned mask = rows[p - glyphs][j];
            for (int i = 0; i < 5; ++i) if (mask & (16u >> i)) {
                for (int dy = 0; dy < scale; ++dy) for (int dx = 0; dx < scale; ++dx) {
                    unsigned col = x + i * scale + dx, row = y + j * scale + dy;
                    if (col < WIDTH && row < HEIGHT) pixels[row][col] = color;
                }
            }
        }
    }
}
static void draw(unsigned ms, D3D_FEATURE_LEVEL level) {
    for (int y = 0; y < HEIGHT; ++y) {
        uint32_t bg = 0xff21140b + (y >> 5) * 0x10100;
        for (int x = 0; x < WIDTH; ++x) pixels[y][x] = bg;
    }
    for (int i = 0; i < 11; ++i) {
        double angle = ms * 0.002 + i * 0.21;
        int cx = 706 + (int)(cos(angle) * 67), cy = 258 + (int)(sin(angle) * 67);
        for (int y = cy - 104; y <= cy + 104; ++y) for (int x = cx - 104; x <= cx + 104; ++x) {
            int d = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (d >= 98 * 98 && d <= 104 * 104) pixels[y][x] = 0xfff5bd42u - i * 0xa0302u;
        }
    }
    label(76, 95, 5, "WINDOWS X64", 0xffbee399);
    label(73, 165, 14, "VIGIL", 0xfffbfcfc);
    label(78, 296, 7, "PC DEMO", 0xffdedac2);
    label(78, 378, 4, level == D3D_FEATURE_LEVEL_11_1 ? "FL 11.1" : "FL 11.0", 0xff73ef4e);
    for (unsigned x = 76; x < 884; ++x)
        for (int y = 464; y < 473; ++y)
            pixels[y][x] = (x - 76) * DURATION < 808 * ms ? 0xff6aed63 : 0xff524135;
}
int main(void) {
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = inst;
    cls.lpszClassName = L"VigilPcControl";
    if (!RegisterClassW(&cls)) return 1;
    HWND w = CreateWindowW(cls.lpszClassName, L"Vigil PC", WS_POPUP | WS_VISIBLE,
                            0, 0, WIDTH, HEIGHT, NULL, NULL, inst, NULL);
    if (!w) return 2;
    ShowWindow(w, SW_SHOW);
    UpdateWindow(w);
    DXGI_SWAP_CHAIN_DESC desc = {0};
    desc.BufferDesc.Width = WIDTH;
    desc.BufferDesc.Height = HEIGHT;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 1;
    desc.OutputWindow = w;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    IDXGISwapChain *chain = NULL;
    ID3D11Device *dev = NULL;
    ID3D11DeviceContext *ctx = NULL;
    ID3D11Texture2D *tex = NULL;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL got = 0;
#ifdef REQUIRE_111
    const UINT count = 1;
#else
    const UINT count = 2;
#endif
    int rc = 3;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
        levels, count, D3D11_SDK_VERSION, &desc, &chain, &dev, &got, &ctx);
    printf("VIGIL_DEMO init=%08lx feature=%x\n", (unsigned long)hr, (unsigned)got);
    fflush(stdout);
    if (FAILED(hr) || (got != levels[0] && (count == 1 || got != levels[1])) || !chain || !ctx || !dev) goto finish;
    rc = 4;
    hr = IDXGISwapChain_GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&tex);
    if (FAILED(hr) || !tex) goto finish;
    DWORD start = GetTickCount();
    unsigned frames = 0;
    MSG msg;
    rc = 5;
    while (GetTickCount() - start < DURATION) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT || msg.message == WM_CLOSE) goto report;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        draw(GetTickCount() - start, got);
        ID3D11DeviceContext_UpdateSubresource(ctx, (ID3D11Resource *)tex, 0, NULL, pixels, WIDTH * 4, 0);
        hr = IDXGISwapChain_Present(chain, 1, 0);
        if (hr != S_OK) goto report;
        ++frames;
        Sleep(24);
    }
    if (frames) rc = 0;
report:
    printf("VIGIL_DEMO frames=%u elapsed=%lu hr=%08lx\n", frames,
            (unsigned long)(GetTickCount() - start), (unsigned long)hr);
    fflush(stdout);
finish:
    if (tex) ID3D11Texture2D_Release(tex);
    if (ctx) ID3D11DeviceContext_Release(ctx);
    if (chain) IDXGISwapChain_Release(chain);
    if (dev) ID3D11Device_Release(dev);
    DestroyWindow(w);
    return rc;
}
