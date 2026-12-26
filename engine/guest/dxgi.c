// Tự kiểm DXGI: GPU, màn hình, chế độ hình, QueryInterface, đếm lượt giữ, dữ liệu riêng; có d3d11.dll thì thử thêm swapchain. Chạy: vigil-run dxgi.exe
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d11.h>
#include <stdio.h>
#include <math.h>

static int ran, bad;
static void check(const char *name, int ok) { ran++; if (!ok) { bad++; printf("SAI  %s\n", name); } fflush(stdout); }
#define REF(o) (IUnknown_AddRef((IUnknown *)(o)), IUnknown_Release((IUnknown *)(o)))
static ULONG drop(void *o) { return IUnknown_Release((IUnknown *)o); }

static int qi_all(void *o, const IID *const *l, int n) { // mỗi giao diện trả đúng một lượt giữ và cùng một IUnknown
    IUnknown *u = NULL, *v; void *p; int ok = IUnknown_QueryInterface((IUnknown *)o, &IID_IUnknown, (void **)&u) == S_OK;
    for (int i = 0; i < n; i++) {
        const ULONG a = REF(o);
        if (IUnknown_QueryInterface((IUnknown *)o, l[i], &p) != S_OK || !p) { printf("  thiếu giao diện %d\n", i); ok = 0; continue; }
        ok &= REF(o) == a + 1 && IUnknown_QueryInterface((IUnknown *)p, &IID_IUnknown, (void **)&v) == S_OK && v == u;
        drop(v); drop(p);
        ok &= REF(o) == a;
    }
    p = (void *)1; ok &= IUnknown_QueryInterface((IUnknown *)o, &IID_IClassFactory, &p) == E_NOINTERFACE && !p;
    drop(u);
    return ok;
}

static void t_private(IDXGIObject *o) {
    static const GUID id = { 1, 2, 3, { 4, 5, 6, 7, 8, 9, 10, 11 } }, id2 = { 2, 2, 3, { 4, 5, 6, 7, 8, 9, 10, 11 } };
    char b[8]; UINT n = 8; IDXGIFactory1 *f, *g = NULL;
    check("GetPrivateData khi chưa có", IDXGIObject_GetPrivateData(o, &id, &n, b) == DXGI_ERROR_NOT_FOUND && n == 0);
    check("SetPrivateData", IDXGIObject_SetPrivateData(o, &id, 5, "abcde") == S_OK);
    n = 0; check("hỏi cỡ", IDXGIObject_GetPrivateData(o, &id, &n, NULL) == S_OK && n == 5);
    n = 3; check("bộ đệm nhỏ", IDXGIObject_GetPrivateData(o, &id, &n, b) == DXGI_ERROR_MORE_DATA && n == 5);
    n = 8; check("GetPrivateData", IDXGIObject_GetPrivateData(o, &id, &n, b) == S_OK && n == 5 && !memcmp(b, "abcde", 5));
    CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f);
    check("SetPrivateDataInterface giữ một lượt", IDXGIObject_SetPrivateDataInterface(o, &id2, (IUnknown *)f) == S_OK && REF(f) == 2);
    n = 0;
    check("cỡ con trỏ giao diện", IDXGIObject_GetPrivateData(o,&id2,&n,NULL) == S_OK && n == sizeof(void *) && REF(f) == 2);
    n = sizeof(void *); check("lấy lại giao diện", IDXGIObject_GetPrivateData(o, &id2, &n, &g) == S_OK && g == f && n == sizeof(void *) && REF(f) == 3);
    if (g) drop(g);
    check("xóa giao diện", IDXGIObject_SetPrivateData(o, &id2, 0, NULL) == S_OK && drop(f) == 0);
    check("xóa hai lần", IDXGIObject_SetPrivateData(o, &id, 0, NULL) == S_OK && IDXGIObject_SetPrivateData(o, &id, 0, NULL) == S_FALSE);
}
static BOOL CALLBACK on_monitor(HMONITOR m, HDC dc, RECT *r, LPARAM p) { (void)dc; ((MONITORINFO *)p)->rcMonitor = *r; ((HMONITOR *)((MONITORINFO *)p + 1))[0] = m; return TRUE; }

static void t_output(IDXGIOutput *o) {
    static const IID *const all[] = { &IID_IDXGIObject, &IID_IDXGIOutput, &IID_IDXGIOutput1, &IID_IDXGIOutput2, &IID_IDXGIOutput3, &IID_IDXGIOutput4, &IID_IDXGIOutput5, &IID_IDXGIOutput6 };
    check("IDXGIOutput tới IDXGIOutput6", qi_all(o, all, 8));
    struct { MONITORINFO i; HMONITOR h; } m = { 0 }; DXGI_OUTPUT_DESC d; MONITORINFOEXW x = { .cbSize = sizeof(x) };
    EnumDisplayMonitors(NULL, NULL, on_monitor, (LPARAM)&m);
    check("GetDesc khớp EnumDisplayMonitors", IDXGIOutput_GetDesc(o, &d) == S_OK && d.Monitor == m.h && EqualRect(&d.DesktopCoordinates, &m.i.rcMonitor) && d.AttachedToDesktop);
    check("tên màn hình", GetMonitorInfoW(d.Monitor, (MONITORINFO *)&x) && !wcscmp(x.szDevice, d.DeviceName));
    UINT n = 0, k; check("số chế độ", IDXGIOutput_GetDisplayModeList(o, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &n, NULL) == S_OK && n >= 5);
    DXGI_MODE_DESC *l = calloc(n + 1, sizeof(*l)), c, w = { 0 }; k = n;
    check("GetDisplayModeList", IDXGIOutput_GetDisplayModeList(o, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &k, l) == S_OK && k == n);
    int up = 1, native = 0;
    for (UINT i = 0; i < n; i++) { up &= !i || l[i].Width > l[i - 1].Width || (l[i].Width == l[i - 1].Width && l[i].Height > l[i - 1].Height); native |= l[i].Width == (UINT)d.DesktopCoordinates.right && l[i].Height == (UINT)d.DesktopCoordinates.bottom; up &= l[i].RefreshRate.Denominator && l[i].Format == DXGI_FORMAT_R8G8B8A8_UNORM; }
    check("chế độ tăng dần, có cỡ gốc", up && native);
    k = 2; check("danh sách ngắn", IDXGIOutput_GetDisplayModeList(o, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &k, l) == DXGI_ERROR_MORE_DATA && k == 2);
    k = 9; check("dạng không hiện được", IDXGIOutput_GetDisplayModeList(o, DXGI_FORMAT_BC1_UNORM, 0, &k, NULL) == S_OK && k == 0);
    w.Width = 1000; w.Height = 700; w.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    check("FindClosestMatchingMode", IDXGIOutput_FindClosestMatchingMode(o, &w, &c, NULL) == S_OK && c.Width == 1024 && c.Height == 768);
    w.Format = 0; check("thiếu dạng và thiết bị", IDXGIOutput_FindClosestMatchingMode(o, &w, &c, NULL) == DXGI_ERROR_INVALID_CALL);
    LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); double ms = 1e9;
    for (int go = 0; go < 8 && ms >= 200; go++) { IDXGIOutput_WaitForVBlank(o); QueryPerformanceCounter(&a); for (int i = 0; i < 6; i++) IDXGIOutput_WaitForVBlank(o); QueryPerformanceCounter(&b); ms = (double)(b.QuadPart - a.QuadPart) * 1e3 / (double)f.QuadPart; } // chậm vì máy tải nặng thì đo lại
    check("WaitForVBlank theo 60 Hz", ms > 80 && ms < 200);
    IDXGIOutput6 *o6; DXGI_OUTPUT_DESC1 d1; IDXGIOutput_QueryInterface(o, &IID_IDXGIOutput6, (void **)&o6);
    check("GetDesc1 là SDR", IDXGIOutput6_GetDesc1(o6, &d1) == S_OK && d1.BitsPerColor == 8 && d1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 && d1.MaxLuminance > 100 && fabsf(d1.WhitePoint[0] - .3127f) < .001f && d1.Monitor == d.Monitor);
    drop(o6); free(l);
}
static int small_budget;
static void t_adapter(IDXGIAdapter1 *a, IDXGIFactory1 *f) {
    static const IID *const all[] = { &IID_IDXGIObject, &IID_IDXGIAdapter, &IID_IDXGIAdapter1, &IID_IDXGIAdapter2, &IID_IDXGIAdapter3, &IID_IDXGIAdapter4 };
    check("IDXGIAdapter tới IDXGIAdapter4", qi_all(a, all, 6));
    DXGI_ADAPTER_DESC d; DXGI_ADAPTER_DESC1 d1; DXGI_ADAPTER_DESC3 d3; IDXGIAdapter4 *a4; LARGE_INTEGER v; IDXGIOutput *o = NULL, *o2 = (void *)1; DXGI_QUERY_VIDEO_MEMORY_INFO q;
    check("GetDesc", IDXGIAdapter1_GetDesc(a, &d) == S_OK && d.Description[0] && d.VendorId && d.DedicatedVideoMemory + d.SharedSystemMemory > 64 << 20);
    printf("GPU: %ls, hãng %04x, loại %04x, %llu MB riêng, %llu MB chung\n", d.Description, d.VendorId, d.DeviceId, (unsigned long long)d.DedicatedVideoMemory >> 20, (unsigned long long)d.SharedSystemMemory >> 20);
    check("GetDesc1", IDXGIAdapter1_GetDesc1(a, &d1) == S_OK && !memcmp(&d, &d1, sizeof(d)) && !(d1.Flags & DXGI_ADAPTER_FLAG_SOFTWARE));
    IDXGIAdapter1_QueryInterface(a, &IID_IDXGIAdapter4, (void **)&a4);
    check("GetDesc3", IDXGIAdapter4_GetDesc3(a4, &d3) == S_OK && !wcscmp(d3.Description, d.Description) && !memcmp(&d3.AdapterLuid, &d.AdapterLuid, 8));
    check("QueryVideoMemoryInfo", IDXGIAdapter4_QueryVideoMemoryInfo(a4, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &q) == S_OK && (small_budget ? q.Budget <= q.CurrentUsage : q.Budget > 64 << 20 && q.CurrentUsage < q.Budget));
    check("QueryVideoMemoryInfo sai nút", IDXGIAdapter4_QueryVideoMemoryInfo(a4, 3, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &q) == E_INVALIDARG);
    if (small_budget) {
        HANDLE event = CreateEventA(NULL, FALSE, FALSE, NULL);
        DWORD cookie = 0;
        check("đăng ký budget", IDXGIAdapter4_RegisterVideoMemoryBudgetChangeNotificationEvent(a4, event, &cookie) == S_OK);
        ID3D11Device *device = NULL;
        ID3D11Buffer *buf = NULL;
        D3D11_BUFFER_DESC desc = { .ByteWidth = 16 << 20, .BindFlags = D3D11_BIND_VERTEX_BUFFER };
        HMODULE m = LoadLibraryA("d3d11.dll");
        PFN_D3D11_CREATE_DEVICE make = m ? (void *)GetProcAddress(m, "D3D11CreateDevice") : NULL;
        HRESULT hr = make ? make(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &device, NULL, NULL) : E_FAIL;
        if (SUCCEEDED(hr)) hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &buf);
        check("budget đổi cả khi không Present", SUCCEEDED(hr) && WaitForSingleObject(event, 4000) == WAIT_OBJECT_0);
        IDXGIAdapter4_UnregisterVideoMemoryBudgetChangeNotification(a4, cookie);
        CloseHandle(event);
        if (buf) drop(buf);
        if (device) drop(device);
    }
    drop(a4);
    check("CheckInterfaceSupport", IDXGIAdapter1_CheckInterfaceSupport(a, &IID_IDXGIDevice, &v) == S_OK && v.QuadPart && IDXGIAdapter1_CheckInterfaceSupport(a, &IID_ID3D11Device, &v) == DXGI_ERROR_UNSUPPORTED);
    IDXGIFactory1 *p; check("GetParent là factory", IDXGIAdapter1_GetParent(a, &IID_IDXGIFactory1, (void **)&p) == S_OK && p == f); if (p) drop(p);
    check("EnumOutputs", IDXGIAdapter1_EnumOutputs(a, 0, &o) == S_OK && o && IDXGIAdapter1_EnumOutputs(a, 1, &o2) == DXGI_ERROR_NOT_FOUND && !o2);
    IDXGIAdapter1 *up; check("cha của màn hình là GPU", IDXGIOutput_GetParent(o, &IID_IDXGIAdapter1, (void **)&up) == S_OK && up == a); if (up) drop(up);
    t_output(o); t_private((IDXGIObject *)o);
    check("màn hình hết lượt giữ", drop(o) == 0);
}
static void t_factory(void) {
    static const IID *const all[] = { &IID_IDXGIObject, &IID_IDXGIFactory, &IID_IDXGIFactory1, &IID_IDXGIFactory2, &IID_IDXGIFactory3, &IID_IDXGIFactory4, &IID_IDXGIFactory5, &IID_IDXGIFactory6, &IID_IDXGIFactory7 };
    IDXGIFactory1 *f = NULL; IDXGIFactory7 *f7; IDXGIFactory *f0; IDXGIAdapter1 *a, *b; void *none = (void *)1; BOOL tear = 0; HWND h = (HWND)1;
    HRESULT(WINAPI * two)(UINT, REFIID, void **) = (void *)GetProcAddress(GetModuleHandleA("dxgi"), "CreateDXGIFactory2");
    check("CreateDXGIFactory", CreateDXGIFactory(&IID_IDXGIFactory, (void **)&f0) == S_OK && drop(f0) == 0);
    check("CreateDXGIFactory1", CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f) == S_OK && REF(f) == 1);
    check("CreateDXGIFactory2", two && two(0, &IID_IDXGIFactory7, (void **)&f7) == S_OK && f7);
    check("giao diện lạ", CreateDXGIFactory1(&IID_IDXGIOutput, &none) == E_NOINTERFACE && !none);
    check("IDXGIFactory tới IDXGIFactory7", qi_all(f, all, 9));
    check("CheckFeatureSupport xé hình", IDXGIFactory7_CheckFeatureSupport(f7, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tear, sizeof(tear)) == S_OK && tear);
    check("CheckFeatureSupport sai cỡ", IDXGIFactory7_CheckFeatureSupport(f7, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tear, 2) == DXGI_ERROR_INVALID_CALL);
    check("IsCurrent", IDXGIFactory1_IsCurrent(f)); check("GetCreationFlags", IDXGIFactory7_GetCreationFlags(f7) == 0);
    check("MakeWindowAssociation", IDXGIFactory1_MakeWindowAssociation(f, NULL, 0) == S_OK && IDXGIFactory1_GetWindowAssociation(f, &h) == S_OK && !h);
    check("EnumAdapters1", IDXGIFactory1_EnumAdapters1(f, 0, &a) == S_OK && REF(f) == 2);
    check("hết GPU", IDXGIFactory1_EnumAdapters1(f, 1, &b) == DXGI_ERROR_NOT_FOUND && !b);
    DXGI_ADAPTER_DESC d; IDXGIAdapter1_GetDesc(a, &d); none = NULL;
    check("EnumAdapterByLuid", IDXGIFactory7_EnumAdapterByLuid(f7, d.AdapterLuid, &IID_IDXGIAdapter, &none) == S_OK && none && drop(none) == 0);
    d.AdapterLuid.LowPart ^= 0x100; check("LUID lạ", IDXGIFactory7_EnumAdapterByLuid(f7, d.AdapterLuid, &IID_IDXGIAdapter, &none) == DXGI_ERROR_NOT_FOUND && !none);
    check("EnumAdapterByGpuPreference", IDXGIFactory7_EnumAdapterByGpuPreference(f7, 0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &IID_IDXGIAdapter4, &none) == S_OK && drop(none) == 0);
    DWORD ck = 0; check("RegisterAdaptersChangedEvent", IDXGIFactory7_RegisterAdaptersChangedEvent(f7, (HANDLE)4, &ck) == S_OK && ck && IDXGIFactory7_UnregisterAdaptersChangedEvent(f7, ck) == S_OK);
    t_adapter(a, f); t_private((IDXGIObject *)a); t_private((IDXGIObject *)f);
    check("factory chờ GPU của nó", drop(f) == 1 && drop(a) == 0 && drop(f7) == 0);
    HRESULT(WINAPI * dbg)(UINT, REFIID, void **) = (void *)GetProcAddress(GetModuleHandleA("dxgi"), "DXGIGetDebugInterface1"); none = (void *)1;
    check("DXGIGetDebugInterface1", dbg && dbg(0, &IID_IUnknown, &none) == E_NOINTERFACE && !none);
    HRESULT(WINAPI * rem)(void) = (void *)GetProcAddress(GetModuleHandleA("dxgi"), "DXGIDeclareAdapterRemovalSupport");
    check("DXGIDeclareAdapterRemovalSupport", rem && rem() == S_OK && rem() == DXGI_ERROR_ALREADY_EXISTS);
}

// ---- swapchain, khi có Direct3D 11 ----
static int sized;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_SIZE) sized++; return DefWindowProcW(h, m, w, l); }
static void pump(void) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m); }
static double qpc_ms(void) { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return (double)a.QuadPart * 1e3 / (double)f.QuadPart; }
static ID3D11Device *dev; static ID3D11DeviceContext *ctx;
static HRESULT paint(IDXGISwapChain *s, UINT sync, UINT flags, float r, float g, float b) {
    ID3D11Texture2D *t; ID3D11RenderTargetView *v; const float c[4] = { r, g, b, 1 };
    HRESULT e = IDXGISwapChain_GetBuffer(s, 0, &IID_ID3D11Texture2D, (void **)&t); if (e) return e;
    e = ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)t, NULL, &v); drop(t); if (e) return e;
    ID3D11DeviceContext_ClearRenderTargetView(ctx, v, c); drop(v);
    return IDXGISwapChain_Present(s, sync, flags);
}
static COLORREF seen(HWND h, int x, int y) { HDC dc = GetDC(h); COLORREF c = GetPixel(dc, x, y); ReleaseDC(h, dc); return c; }
static void t_chain(IDXGIFactory2 *f, HWND h, UINT effect, UINT count) {
    static const IID *const all[] = { &IID_IDXGIObject, &IID_IDXGIDeviceSubObject, &IID_IDXGISwapChain, &IID_IDXGISwapChain1, &IID_IDXGISwapChain2, &IID_IDXGISwapChain3, &IID_IDXGISwapChain4 };
    const int flip = effect >= 3; DXGI_SWAP_CHAIN_DESC d = { 0 }, g; IDXGISwapChain *s = NULL; IDXGISwapChain3 *s3; UINT n = 0; RECT rc; GetClientRect(h, &rc);
    d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = count; d.OutputWindow = h; d.Windowed = TRUE; d.SwapEffect = effect; d.Flags = flip ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT : 0;
    const ULONG held = REF(dev), fheld = REF(f);
    HRESULT e = IDXGIFactory2_CreateSwapChain(f, (IUnknown *)dev, &d, &s);
    if (e) { printf("  CreateSwapChain: %08lx\n", (unsigned long)e); check("CreateSwapChain", 0); return; }
    check("swapchain giữ thiết bị và factory", REF(dev) > held && REF(f) == fheld + 1);
    check("IDXGISwapChain tới IDXGISwapChain4", qi_all(s, all, 7));
    check("GetDesc tự lấy cỡ cửa sổ", IDXGISwapChain_GetDesc(s, &g) == S_OK && g.BufferDesc.Width == (UINT)rc.right && g.BufferDesc.Height == (UINT)rc.bottom && g.OutputWindow == h && g.Windowed && g.SwapEffect == effect);
    IDXGISwapChain_QueryInterface(s, &IID_IDXGISwapChain3, (void **)&s3);
    HANDLE w = flip ? IDXGISwapChain3_GetFrameLatencyWaitableObject(s3) : NULL;
    if (flip) { check("đối tượng chờ khung", w && WaitForSingleObject(w, 0) == WAIT_OBJECT_0 && WaitForSingleObject(w, 0) == WAIT_TIMEOUT); }
    check("PRESENT_TEST không đếm", IDXGISwapChain_Present(s, 0, DXGI_PRESENT_TEST) == S_OK && IDXGISwapChain_GetLastPresentCount(s, &n) == S_OK && n == 0);
    check("Present", paint(s, 1, 0, 1, 0, 0) == S_OK && IDXGISwapChain_GetLastPresentCount(s, &n) == S_OK && n == 1);
    if (flip) check("khung xong thì được vẽ tiếp", WaitForSingleObject(w, 1000) == WAIT_OBJECT_0); else Sleep(60);
    COLORREF c = seen(h, 20, 20); for (int i = 0; i < 50 && c != RGB(255, 0, 0); i++) { Sleep(20); c = seen(h, 20, 20); } // máy bận thì khung ra chậm
    if (c != RGB(255, 0, 0)) printf("  thấy màu %06lx\n", (unsigned long)c); check("cửa sổ màu đỏ", c == RGB(255, 0, 0));
    check("SyncInterval quá lớn", IDXGISwapChain_Present(s, 5, 0) == DXGI_ERROR_INVALID_CALL);
    check("xé hình phải có cờ và interval 0", IDXGISwapChain_Present(s, 1, DXGI_PRESENT_ALLOW_TEARING) == DXGI_ERROR_INVALID_CALL && (IDXGISwapChain_Present(s, 0, DXGI_PRESENT_ALLOW_TEARING) == S_OK) == flip);
    double t; int go = 0; do { t = qpc_ms(); for (int i = 0; i < 12; i++) paint(s, 1, 0, 0, 1, 0); t = qpc_ms() - t; } while (t >= 400 && ++go < 8); check("nhịp 60 Hz", t > 120 && t < 400); // chậm có thể vì máy đang tải nặng nên đo lại; nhanh hơn nhịp thì sai ngay
    t = qpc_ms(); for (int i = 0; i < 60; i++) paint(s, 0, 0, 0, 0, 1); t = qpc_ms() - t; printf("  kiểu %u, không chờ nhịp: %.0f khung mỗi giây\n", effect, 60e3 / t);
    ID3D11DeviceContext_ClearState(ctx); ID3D11DeviceContext_Flush(ctx);
    SetWindowPos(h, NULL, 0, 0, 500, 400, SWP_NOMOVE | SWP_NOZORDER); GetClientRect(h, &rc); pump();
    check("ResizeBuffers", IDXGISwapChain_ResizeBuffers(s, 0, 0, 0, 0, d.Flags) == S_OK && IDXGISwapChain_GetDesc(s, &g) == S_OK && g.BufferDesc.Width == (UINT)rc.right && g.BufferDesc.Height == (UINT)rc.bottom && g.BufferCount == count);
    check("vẽ sau khi đổi cỡ", paint(s, 1, 0, 0, 1, 1) == S_OK); Sleep(80);
    c = 0; for (int i = 0; i < 50 && (c = seen(h, rc.right - 5, rc.bottom - 5)) != RGB(0, 255, 255); i++) Sleep(20);
    check("màu sau khi đổi cỡ", c == RGB(0, 255, 255));
    DXGI_MODE_DESC m = { 320, 200, { 0, 0 }, 0, 0, 0 }; IDXGISwapChain_ResizeTarget(s, &m); GetClientRect(h, &rc); check("ResizeTarget", rc.right == 320 && rc.bottom == 200);
    BOOL full = 0; IDXGIOutput *o = NULL; RECT a, b; GetWindowRect(h, &a);
    check("SetFullscreenState", IDXGISwapChain_SetFullscreenState(s, TRUE, NULL) == S_OK && IDXGISwapChain_GetFullscreenState(s, &full, &o) == S_OK && full && o); if (o) drop(o);
    GetClientRect(h, &rc); check("cửa sổ phủ màn hình", rc.right == GetSystemMetrics(SM_CXSCREEN) && rc.bottom == GetSystemMetrics(SM_CYSCREEN));
    check("vẽ khi toàn màn hình", paint(s, 1, 0, 1, 1, 0) == S_OK); pump();
    check("về cửa sổ", IDXGISwapChain_SetFullscreenState(s, FALSE, NULL) == S_OK && GetWindowRect(h, &b) && EqualRect(&a, &b));
    ShowWindow(h, SW_MINIMIZE); pump(); check("thu nhỏ: OCCLUDED", paint(s, 0, 0, 0, 0, 0) == DXGI_STATUS_OCCLUDED && IDXGISwapChain_Present(s, 0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED); ShowWindow(h, SW_RESTORE); pump();
    check("GetCurrentBackBufferIndex", IDXGISwapChain3_GetCurrentBackBufferIndex(s3) == 0);
    IDXGIDevice *dd; check("GetDevice", IDXGISwapChain_GetDevice(s, &IID_IDXGIDevice, (void **)&dd) == S_OK); if (dd) drop(dd);
    IDXGIOutput *co; check("GetContainingOutput", IDXGISwapChain_GetContainingOutput(s, &co) == S_OK && drop(co) == 0);
    DXGI_FRAME_STATISTICS fs; check("GetFrameStatistics", IDXGISwapChain_GetFrameStatistics(s, &fs) == S_OK && fs.PresentCount > 70 && fs.SyncQPCTime.QuadPart);
    if (w) CloseHandle(w);
    ID3D11DeviceContext_ClearState(ctx); ID3D11DeviceContext_Flush(ctx);
    drop(s3); check("swapchain hết lượt giữ", drop(s) == 0);
    if (REF(dev) != held) printf("  thiết bị còn %lu lượt giữ, trước là %lu\n", REF(dev), held);
    check("trả thiết bị và factory", REF(dev) == held && REF(f) == fheld);
}
static void t_swap(void) {
    HMODULE m = LoadLibraryA("d3d11.dll"); PFN_D3D11_CREATE_DEVICE make = m ? (void *)GetProcAddress(m, "D3D11CreateDevice") : NULL; D3D_FEATURE_LEVEL fl;
    if (!make) { printf("bỏ qua swapchain: chưa có d3d11.dll\n"); return; }
    HRESULT e = make(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, &fl, &ctx);
    if (e) { printf("D3D11CreateDevice: %08lx\n", (unsigned long)e); check("D3D11CreateDevice", 0); return; }
    static const IID *const all[] = { &IID_IDXGIObject, &IID_IDXGIDevice, &IID_IDXGIDevice1, &IID_IDXGIDevice2, &IID_IDXGIDevice3, &IID_IDXGIDevice4 };
    IDXGIDevice1 *d; IDXGIAdapter *a = NULL; IDXGIFactory2 *f = NULL; UINT n = 0;
    check("IDXGIDevice của thiết bị", ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice1, (void **)&d) == S_OK);
    check("IDXGIDevice tới IDXGIDevice4", qi_all(d, all, 6));
    check("nhịp chờ mặc định", IDXGIDevice1_GetMaximumFrameLatency(d, &n) == S_OK && n == 3 && IDXGIDevice1_SetMaximumFrameLatency(d, 17) == DXGI_ERROR_INVALID_CALL);
    check("thiết bị tới GPU tới factory", IDXGIDevice1_GetAdapter(d, &a) == S_OK && IDXGIAdapter_GetParent(a, &IID_IDXGIFactory2, (void **)&f) == S_OK && f);
    drop(a); drop(d);
    WNDCLASSW c = { .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"dxgi" }; RegisterClassW(&c);
    static const UINT kinds[][2] = { { DXGI_SWAP_EFFECT_DISCARD, 1 }, { DXGI_SWAP_EFFECT_SEQUENTIAL, 2 }, { 3, 3 }, { 4, 2 } };
    for (int i = 0; i < 4; i++) { HWND h = CreateWindowW(L"dxgi", L"dxgi", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 400, 300, NULL, NULL, c.hInstance, NULL); pump(); t_chain(f, h, kinds[i][0], kinds[i][1]); DestroyWindow(h); pump(); }
    RECT r; IDXGISwapChain *s = (void *)1; DXGI_SWAP_CHAIN_DESC bd = { 0 }; bd.BufferCount = 1; bd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; bd.SampleDesc.Count = 1; bd.Windowed = TRUE;
    check("swapchain không có cửa sổ", IDXGIFactory2_CreateSwapChain(f, (IUnknown *)dev, &bd, &s) == DXGI_ERROR_INVALID_CALL && !s);
    bd.OutputWindow = CreateWindowW(L"dxgi", L"dxgi", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, c.hInstance, NULL); bd.SwapEffect = 4;
    check("flip cần ít nhất hai ảnh", IDXGIFactory2_CreateSwapChain(f, (IUnknown *)dev, &bd, &s) == DXGI_ERROR_INVALID_CALL);
    bd.BufferCount = 2; bd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; check("flip không nhận sRGB", IDXGIFactory2_CreateSwapChain(f, (IUnknown *)dev, &bd, &s) == DXGI_ERROR_INVALID_CALL);
    bd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; DXGI_SWAP_CHAIN_DESC hd; GetClientRect(bd.OutputWindow, &r);
    check("cửa sổ còn ẩn vẫn cho cỡ đúng", IDXGIFactory2_CreateSwapChain(f, (IUnknown *)dev, &bd, &s) == S_OK && IDXGISwapChain_GetDesc(s, &hd) == S_OK && hd.BufferDesc.Width == (UINT)r.right && hd.BufferDesc.Height == (UINT)r.bottom && drop(s) == 0);
    bd.BufferDesc.Width = 800; bd.BufferDesc.Height = 600; bd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    check("swapchain được đổi chế độ hình", IDXGIFactory2_CreateSwapChain(f, (IUnknown *)dev, &bd, &s) == S_OK);
    check("vào toàn màn hình 800x600", IDXGISwapChain_SetFullscreenState(s, TRUE, NULL) == S_OK && GetClientRect(bd.OutputWindow, &r) && r.right == 800 && r.bottom == 600 && GetSystemMetrics(SM_CXSCREEN) == 800);
    DXGI_MODE_DESC md = { 1280, 720, { 0, 0 }, 0, 0, 0 };
    check("ResizeTarget đổi chế độ", IDXGISwapChain_ResizeTarget(s, &md) == S_OK && GetClientRect(bd.OutputWindow, &r) && r.right == 1280 && r.bottom == 720 && paint(s, 0, 0, 1, 1, 1) == S_OK);
    ID3D11DeviceContext_ClearState(ctx); ID3D11DeviceContext_Flush(ctx);
    check("hủy lúc toàn màn hình thì trả lại chế độ cũ", drop(s) == 0 && GetSystemMetrics(SM_CXSCREEN) == sw && GetSystemMetrics(SM_CYSCREEN) == sh);
    check("factory hết lượt giữ", drop(f) == 0);
    check("thông báo đổi cỡ", sized > 8);
    drop(ctx); drop(dev);
}
int main(int argc, char **argv) {
    small_budget = argc > 1 && !lstrcmpA(argv[1], "budget");
    SetConsoleOutputCP(65001);
    t_factory(); if (!small_budget) t_swap();
    printf("%s: %d kiểm, %d sai\n", bad ? "SAI" : "ĐẠT", ran, bad);
    return bad != 0;
}
