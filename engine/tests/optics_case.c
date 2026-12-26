#ifdef _WIN32
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    assert(argc == 3);
    int w = atoi(argv[1]), h = atoi(argv[2]);
    assert(GetSystemMetrics(SM_CXSCREEN) == w && GetSystemMetrics(SM_CYSCREEN) == h);
    DEVMODEW m = { .dmSize = sizeof(m) };
    assert(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &m));
    assert(m.dmPelsWidth == (DWORD)w && m.dmPelsHeight == (DWORD)h);
    int found = 0;
    for (DWORD i = 0; EnumDisplaySettingsW(NULL, i, &m); i++)
        if (m.dmPelsWidth == (DWORD)w && m.dmPelsHeight == (DWORD)h) found++;
    assert(found);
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
    DestroyWindow(window);
    printf("OK %dx%d\n", w, h);
    return 0;
}
#else
#include "../toi_uu.h"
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
