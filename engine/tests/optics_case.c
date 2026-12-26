#if !defined(_WIN32) || defined(TEST_SCENE)
#include "../canh.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static void scene_cases(void) {
    SceneSummary summary = {0};
    SceneCounts list = {.draws=600,.passes=7};
    scene_size_add(&list,1280,720);
    scene_size_add(&list,64,64);
    for (int i = 0; i < 300; i++) {
        SceneCounts frame = {.lists=2};
        scene_count_add(&frame,&list);
        scene_count_add(&frame,&list);
        scene_tally(&summary,&frame,i%3 ? "A" : "B");
    }
    assert(summary.frames == 300 && summary.used == 2 && summary.total.sizes == 2);
    assert(summary.total.lists == 600 && summary.total.draws == 360000 && summary.total.passes == 4200);
    assert(summary.row[0].frames == 100 && summary.row[1].draws == 240000);
    for (unsigned i = 1; i <= SCENE_SIZES; i++) scene_size_add(&list,i,i);
    assert(list.sizes == SCENE_SIZES && list.overflow);
    static SceneHistory history;
    static SceneLog a, b;
    SceneImage back = {1,0,0,1280,720}, color = {2,0,0,1280,720}, z = {3,0,0,1280,720};
    SceneImage map = {4,0,0,64,64}, shadow = {5,0,0,64,64}, font = {6,0,0,16,16};
    scene_add(&a,(SceneDraw){ .depth = shadow });
    scene_add(&a,(SceneDraw){ .color = map });
    SceneDraw world = { .color = color, .depth = z, .count = 2, .input = {map,shadow},
                        .flags = SC_FULL | SC_PERSPECTIVE };
    for (int i = 0; i < 4; i++) scene_add(&a,world);
    assert(a.draws[5].previous == 4 && a.draws[5].previous_z == 4);
    assert(a.draws[2].writer[0] == 1 && a.draws[2].writer[1] == 0);
    scene_add(&b,(SceneDraw){ .color = back, .flags = SC_FULL | SC_FLAT, .shader = SC_DIMENSIONS | SC_LOAD,
                              .count = 1, .input = {color} });
    scene_add(&b,(SceneDraw){ .color = back, .flags = SC_BLEND | SC_FLAT | SC_ATLAS,
                              .count = 1, .input = {font} });
    SceneLog *g = &history.frame;
    b.draws[1].flags = SC_FLAT | SC_BLEND;
    b.draws[1].clip_w = b.draws[1].clip_h = 16;
    b.draws[1].shader = SC_LOAD;
    scene_classify(&b.draws[1]);
    assert(b.draws[1].flags & SC_ATLAS);
    for (int i = 0; i < 6; i++) {
        back.generation = 10 + i%2;
        b.draws[0].color = b.draws[1].color = back;
        scene_append(g,&a);
        scene_append(g,&b);
        assert(g->draws[6].writer[0] == 5);
        assert(!scene_matches(&history,back,1072,482,4,67));
        ScenePlan p = scene_select(&history,back,1072,482,4,67);
        if (i < 4) assert(p.reason && !p.w);
        else assert(!p.reason && p.first == 2 && p.post == 6 && p.hud == 7 &&
                    p.w == 858 && p.h == 482);
    }
    scene_append(g,&a);
    scene_append(g,&b);
    assert(scene_matches(&history,back,1072,482,4,67));
    assert(!scene_matches(&history,back,1072,482,4,75));
    g->draws[7].input[0].generation++;
    assert(!scene_matches(&history,back,1072,482,4,67));
    g->n = 0;
    for (int i = 0; i < 15; i++) {
        for (int k = 0; k < 4; k++) {
            scene_append(g,&a);
            if (i == 0) scene_add(g,(SceneDraw){ .color = map, .input = {color}, .count = 1 });
            SceneDraw post = b.draws[0], hud = b.draws[1];
            if (i == 1) hud.flags &= ~SC_FLAT;
            if (i == 2) post.input[0].generation++;
            if (i == 3) post.input[0].layer++;
            if (i == 4) post.input[0].mip++;
            if (i == 5) g->draws[3].flags |= SC_UNSAFE;
            if (i == 6) g->draws[3].depth = shadow;
            if (i == 7) g->draws[4].flags = SC_FULL;
            if (i == 8) g->error = "readback";
            if (i == 9) { post.count = 2; post.input[1] = map; }
            if (i == 12) g->draws[2].input[0] = back;
            if (i == 13) post.shader = SC_LOAD;
            if (i == 14) g->draws[2].input[0] = color;
            scene_add(g,post);
            scene_add(g,hud);
            assert(scene_select(&history,back,i == 10 ? 1280 : 1072,482,4,i == 11 ? 100 : 67).reason);
        }
    }
    SceneDraw mrt = world, mix = b.draws[0];
    mrt.n_extra = 1; mrt.extra[0] = (SceneImage){25,0,0,1280,720};
    mix.count = 2; mix.input[1] = mrt.extra[0];
    for (int k = 0; k < 4; k++) {
        for (int j = 0; j < 4; j++) scene_add(g,mrt);
        if (k == 3) mix.input[1].generation++;
        scene_add(g,mix);
        scene_add(g,b.draws[1]);
        assert(g->draws[3].previous_extra[0] == 2);
        assert((scene_select(&history,back,1072,482,4,67).reason == NULL) == (k == 2));
    }
    for (int i = 0; i <= SCENE_LIMIT; i++) scene_add(g,world);
    assert(g->error && g->n == SCENE_LIMIT);
    assert(scene_select(&history,back,1072,482,4,67).reason);
    SceneImage tiny = {7,0,0,640,360};
    SceneViewport v = {-2,720,1280,-720,0.25f,0.75f};
    assert(scene_viewport(&v,back,tiny));
    assert(v.x == -1 && v.y == 360 && v.width == 640 && v.height == -360 &&
           v.near_z == 0.25f && v.far_z == 0.75f);
    SceneRect r = scene_rect((SceneRect){-1,3,1281,719},back,tiny);
    assert(!r.left && r.top == 1 && r.right == 640 && r.bottom == 360);
    r = scene_rect((SceneRect){3,3,3,7},back,tiny);
    assert(r.left == r.right);
    SceneRect s = {0,0,4,4}, d = {1,1,5,5};
    assert(!scene_transfer(&s,&d,back,tiny,false,1,1));
    d = (SceneRect){2,2,6,6};
    assert(!scene_transfer(&s,&d,back,tiny,true,1,1));
    assert(scene_transfer(&s,&d,back,tiny,true,4,1) && d.left == 1 && s.right == 2);
    int u, v1;
    assert(!scene_load(-1,0,back,tiny,&u,&v1));
    assert(scene_load(1279,719,back,tiny,&u,&v1) && u == 639 && v1 == 359);
    uint32_t x = 80, y = 45;
    assert(!scene_groups(&x,&y,back,tiny,16,16,true,true));
    assert(!scene_groups(&x,&y,back,tiny,16,16,false,false));
    assert(scene_groups(&x,&y,back,tiny,16,16,true,false) && x == 40 && y == 23);
    for (int i = 0; i < 6; i++) {
        int ratio = ((int[]){50,55,67,75,85,100})[i];
        tiny.w = optics_size(back.w,4,ratio);
        tiny.h = optics_size(back.h,4,ratio);
        for (int j = 0; j < (int)back.w; j++) {
            assert(scene_load(j,0,back,tiny,&u,&v1));
            assert(scene_load(u,v1,tiny,back,&v1,&u));
            assert(v1 >= j-1 && v1 <= j+1);
        }
    }
    for (int i = 0; i < 5; i++) {
        scene_append(g,&a);
        scene_append(g,&b);
        if (i == 3) g->draws[3].clip_w++;
        ScenePlan p = scene_select(&history,back,i == 4 ? 1070 : 1072,482,4,67);
        assert((p.reason == NULL) == (i == 2));
    }
    x = 160; y = 90;
    assert(scene_groups(&x,&y,back,(SceneImage){.w=858,.h=482},8,8,true,false));
    assert(x == 108 && y == 61);
    uint32_t code[] = {0x50,4,0x0100003d,0x0100002d};
    assert(scene_shader(code,4) == (SC_DIMENSIONS|SC_LOAD));
    code[3] = 0x0200002d;
    assert(!scene_shader(code,4));
    uint32_t vs[] = {0x10050,20,0x04000067,0x1020f2,0,1,
        0x08000036,0x1000c2,1,0x4002,0,0,0,0x3f800000,
        0x05000036,0x1020f2,0,0x100e46,1,0x0100003e};
    assert(scene_shader(vs,20) == SC_FLAT);
    vs[18] = 2;
    assert(!scene_shader(vs,20));
    uint32_t ps[] = {0x50,0,
        0x04002064,0x101032,0,1,
        0x0700103d,0x100032,0,0x4001,0,0x107e46,0,
        0x05000056,0x100032,0,0x100046,0,
        0x07000038,0x100032,0,0x101046,0,0x100046,0,
        0x0a000038,0x100032,0,0x100046,0,0x4002,0x3a4ccccd,0x3ab60b61,0,0,
        0x0500001b,0x100032,0,0x100046,0,
        0x05000036,0x100032,0,0x100046,0,
        0x08000036,0x100042,0,0x4002,0,0,0,0,
        0x0700002d,0x1020f2,0,0x100e46,0,0x107e46,0,0x0100003e};
    ps[1] = sizeof ps / sizeof ps[0];
    SceneImage logical;
    ps[59] = 1;
    assert(!scene_patch_post(ps,ps[1],4,67,&logical,NULL));
    ps[59] = 0;
    assert(scene_patch_post(ps,ps[1],4,67,&logical,NULL));
    assert(logical.w == 1280 && logical.h == 720);
    float inv[2];
    memcpy(inv,ps+31,sizeof inv);
    assert(inv[0] == 1.f/858 && inv[1] == 1.f/482);
    puts("OK scene graph and coordinates");
}
#endif

#ifdef TEST_SCENE
int main(void) { scene_cases(); return 0; }
#elif defined(_WIN32)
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
    scene_cases();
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
