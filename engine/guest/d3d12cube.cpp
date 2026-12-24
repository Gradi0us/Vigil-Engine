// Direct3D 12 qua VKD3D-Proton: xóa, đọc ngược, rồi khối lập phương có texture và chiều sâu, trình qua DXGI.
// d3d12cube.exe [số khung]. Cần d3d12.dll, d3d12core.dll của VKD3D và dxgi.dll của DXVK đặt cạnh EXE.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "d3d_dxbc.h"

static void fail(const char *what, HRESULT r) { printf("SAI %s: %08lx\n", what, (unsigned long)r); fflush(stdout); ExitProcess(1); }
#define OK(x) do { HRESULT r_ = (x); if (FAILED(r_)) fail(#x, r_); } while (0)
#define ID(T, p) __uuidof(T), (void **)(p)
enum { BUFFERS = 2, WIDTH = 640, HEIGHT = 480 };
static ID3D12Device *dev; static ID3D12CommandQueue *queue; static ID3D12CommandAllocator *alloc[BUFFERS]; static ID3D12GraphicsCommandList *list; static ID3D12Fence *fence; static HANDLE event; static UINT64 mark, done[BUFFERS];
static int bad;

static D3D12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE t) { D3D12_HEAP_PROPERTIES h = {}; h.Type = t; h.CreationNodeMask = h.VisibleNodeMask = 1; return h; }
static ID3D12Resource *buffer(UINT64 size, D3D12_HEAP_TYPE t, const void *data = NULL) {
    D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = size; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES h = heap(t); ID3D12Resource *r;
    OK(dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, t == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ, NULL, ID(ID3D12Resource, &r)));
    if (data) { void *m; OK(r->Map(0, NULL, &m)); memcpy(m, data, (size_t)size); r->Unmap(0, NULL); }
    return r;
}
static ID3D12Resource *texture(UINT w, UINT h, DXGI_FORMAT f, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES s, const D3D12_CLEAR_VALUE *cv) {
    D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = d.MipLevels = 1; d.Format = f; d.SampleDesc.Count = 1; d.Flags = flags;
    D3D12_HEAP_PROPERTIES hp = heap(D3D12_HEAP_TYPE_DEFAULT); ID3D12Resource *r; OK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, s, cv, ID(ID3D12Resource, &r))); return r;
}
static void barrier(ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER x = {}; x.Transition.pResource = r; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; x.Transition.StateBefore = a; x.Transition.StateAfter = b; list->ResourceBarrier(1, &x); }
static void wait(UINT64 v) { if (fence->GetCompletedValue() < v) { OK(fence->SetEventOnCompletion(v, event)); WaitForSingleObject(event, INFINITE); } }
static UINT64 run(void) { OK(list->Close()); ID3D12CommandList *l = list; queue->ExecuteCommandLists(1, &l); OK(queue->Signal(fence, ++mark)); return mark; }
static ID3D12DescriptorHeap *descriptors(D3D12_DESCRIPTOR_HEAP_TYPE t, UINT n, bool visible = false) { D3D12_DESCRIPTOR_HEAP_DESC d = { t, n, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 }; ID3D12DescriptorHeap *h; OK(dev->CreateDescriptorHeap(&d, ID(ID3D12DescriptorHeap, &h))); return h; }
static void copy_out(ID3D12Resource *t, ID3D12Resource *b, UINT pitch) {
    D3D12_TEXTURE_COPY_LOCATION s = {}, d = {}; s.pResource = t; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; d.pResource = b; d.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    D3D12_RESOURCE_DESC q = t->GetDesc(); d.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, (UINT)q.Width, q.Height, 1, pitch }; list->CopyTextureRegion(&d, 0, 0, 0, &s, NULL);
}
static void want(const char *what, UINT got, UINT must) {
    bool ok = true; for (int k = 0; k < 32; k += 8) if (abs((int)(got >> k & 255) - (int)(must >> k & 255)) > 1) ok = false;
    printf("%s %s: %08x\n", ok ? "đạt" : (bad++, "SAI"), what, got); fflush(stdout);
}

struct Mat { float m[16]; };
static Mat mul(const Mat &a, const Mat &b) { Mat o; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float v = 0; for (int k = 0; k < 4; k++) v += a.m[k * 4 + r] * b.m[c * 4 + k]; o.m[c * 4 + r] = v; } return o; }
static Mat turn(float a, float b) { float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b); return mul(Mat{ { 1, 0, 0, 0, 0, cb, sb, 0, 0, -sb, cb, 0, 0, 0, 0, 1 } }, Mat{ { ca, 0, -sa, 0, 0, 1, 0, 0, sa, 0, ca, 0, 0, 0, 0, 1 } }); }
static bool quit;
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DESTROY) { quit = true; PostQuitMessage(0); return 0; } return DefWindowProcA(w, m, a, b); }

int main(int argc, char **argv) {
    int limit = argc > 1 ? atoi(argv[1]) : 0;
    IDXGIFactory4 *fac; IDXGIAdapter1 *ad; OK(CreateDXGIFactory1(ID(IDXGIFactory4, &fac))); OK(fac->EnumAdapters1(0, &ad));
    DXGI_ADAPTER_DESC1 desc; ad->GetDesc1(&desc);
    OK(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_11_0, ID(ID3D12Device, &dev)));
    static const D3D_FEATURE_LEVEL all[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_12_1, (D3D_FEATURE_LEVEL)0xc200 };
    D3D12_FEATURE_DATA_FEATURE_LEVELS fl = { 5, all, D3D_FEATURE_LEVEL_11_0 }; dev->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &fl, sizeof(fl));
    printf("GPU: %ls, D3D12 mức %x.%x\n", desc.Description, fl.MaxSupportedFeatureLevel >> 12, fl.MaxSupportedFeatureLevel >> 8 & 15); fflush(stdout);
    D3D12_COMMAND_QUEUE_DESC qd = {}; OK(dev->CreateCommandQueue(&qd, ID(ID3D12CommandQueue, &queue)));
    for (int k = 0; k < BUFFERS; k++) OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &alloc[k])));
    OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc[0], NULL, ID(ID3D12GraphicsCommandList, &list))); OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &fence))); event = CreateEventA(NULL, FALSE, FALSE, NULL);

    ID3D12DescriptorHeap *rh = descriptors(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, BUFFERS + 1), *dh = descriptors(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1), *sh = descriptors(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, true);
    UINT step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); D3D12_CPU_DESCRIPTOR_HANDLE rt0 = rh->GetCPUDescriptorHandleForHeapStart(), ds = dh->GetCPUDescriptorHandleForHeapStart(), off = { rt0.ptr + BUFFERS * step };
    // 1. xóa rồi đọc ngược
    const float col[4] = { 0.25f, 0.5f, 0.75f, 1 }; D3D12_CLEAR_VALUE cv = {}; cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM; memcpy(cv.Color, col, 16);
    ID3D12Resource *t = texture(64, 64, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET, &cv), *rb = buffer(2560 * HEIGHT + 256, D3D12_HEAP_TYPE_READBACK);
    dev->CreateRenderTargetView(t, NULL, off); list->ClearRenderTargetView(off, col, 0, NULL); barrier(t, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); copy_out(t, rb, 256);
    // 2. nạp texture gạch
    static UINT px[128 * 128]; for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) { int row = y / 16, bx = (x + (row & 1) * 16) % 32; bool line = y % 16 < 2 || bx < 2; int n = (x * 7 + y * 13) % 17; px[y * 128 + x] = 0xff000000u | (line ? 0xc8c8c0u : (UINT)(0xb0 + n) << 16 | (UINT)(0x60 + n) << 8 | (UINT)(0x30 + n)); }
    ID3D12Resource *up = buffer(sizeof(px), D3D12_HEAP_TYPE_UPLOAD, px), *tex = texture(128, 128, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, NULL);
    { D3D12_TEXTURE_COPY_LOCATION s = {}, d = {}; d.pResource = tex; d.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; s.pResource = up; s.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; s.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, 128, 128, 1, 512 }; list->CopyTextureRegion(&d, 0, 0, 0, &s, NULL); }
    barrier(tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); dev->CreateShaderResourceView(tex, NULL, sh->GetCPUDescriptorHandleForHeapStart());
    wait(run()); UINT *m; OK(rb->Map(0, NULL, (void **)&m)); want("ClearRenderTargetView", m[20 * 64 + 10], 0xffbf8040); rb->Unmap(0, NULL);

    // 3. root signature, pipeline
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 }; D3D12_ROOT_PARAMETER rp[2] = {}; rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rp[1].DescriptorTable = { 1, &range };
    D3D12_STATIC_SAMPLER_DESC sm = {}; sm.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; sm.AddressU = sm.AddressV = sm.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sm.MaxLOD = D3D12_FLOAT32_MAX; sm.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    D3D12_ROOT_SIGNATURE_DESC rd = { 2, rp, 1, &sm, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT }; ID3DBlob *blob; OK(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, NULL));
    ID3D12RootSignature *root; OK(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), ID(ID3D12RootSignature, &root)));
    std::vector<BYTE> vs = cube_vs(), ps = cube_ps();
    const D3D12_INPUT_ELEMENT_DESC el[3] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 } };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd = {}; pd.pRootSignature = root; pd.VS = { vs.data(), vs.size() }; pd.PS = { ps.data(), ps.size() }; pd.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; pd.SampleMask = ~0u; pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
    pd.DepthStencilState.DepthEnable = TRUE; pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL; pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS; pd.InputLayout = { el, 3 }; pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.DSVFormat = DXGI_FORMAT_D32_FLOAT; pd.SampleDesc.Count = 1;
    ID3D12PipelineState *pso; OK(dev->CreateGraphicsPipelineState(&pd, ID(ID3D12PipelineState, &pso)));

    float vert[24 * 8] = {}; WORD index[36]; float *o = vert;
    for (int f = 0; f < 6; f++) {
        int ax = f / 2, p = (ax + 1) % 3, q = (ax + 2) % 3; float s = f & 1 ? 1.f : -1.f; static const WORD tri[6] = { 0, 1, 2, 1, 3, 2 };
        for (int k = 0; k < 4; k++, o += 8) { o[ax] = s; o[p] = k & 1 ? 1.f : -1.f; o[q] = k & 2 ? 1.f : -1.f; o[3 + ax] = s; o[6] = (float)(k & 1); o[7] = (float)(k >> 1); }
        for (int k = 0; k < 6; k++) index[f * 6 + k] = (WORD)(f * 4 + tri[k]);
    }
    ID3D12Resource *vb = buffer(sizeof(vert), D3D12_HEAP_TYPE_UPLOAD, vert), *ib = buffer(sizeof(index), D3D12_HEAP_TYPE_UPLOAD, index), *cb = buffer(256 * 2 * BUFFERS, D3D12_HEAP_TYPE_UPLOAD); BYTE *cm; OK(cb->Map(0, NULL, (void **)&cm));
    D3D12_CLEAR_VALUE dv = {}; dv.Format = DXGI_FORMAT_D32_FLOAT; dv.DepthStencil.Depth = 1; ID3D12Resource *zt = texture(WIDTH, HEIGHT, DXGI_FORMAT_D32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE, &dv); dev->CreateDepthStencilView(zt, NULL, ds);

    WNDCLASSA wc = {}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "d3d12cube"; wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW); RegisterClassA(&wc);
    RECT rc = { 0, 0, WIDTH, HEIGHT }; AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, 0);
    HWND win = CreateWindowA("d3d12cube", "Direct3D 12 trong Vigil", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 40, rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, wc.hInstance, NULL);
    DXGI_SWAP_CHAIN_DESC1 sd = {}; sd.Width = WIDTH; sd.Height = HEIGHT; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = BUFFERS; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1 *c1; IDXGISwapChain3 *chain; OK(fac->CreateSwapChainForHwnd(queue, win, &sd, NULL, NULL, &c1)); OK(c1->QueryInterface(ID(IDXGISwapChain3, &chain)));
    ID3D12Resource *back[BUFFERS]; for (UINT k = 0; k < BUFFERS; k++) { OK(chain->GetBuffer(k, ID(ID3D12Resource, &back[k]))); dev->CreateRenderTargetView(back[k], NULL, { rt0.ptr + k * step }); }

    LARGE_INTEGER t0, t1, hz; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t0);
    int frame = 0;
    while (!quit && (!limit || frame < limit)) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        UINT k = chain->GetCurrentBackBufferIndex(); wait(done[k]); OK(alloc[k]->Reset()); OK(list->Reset(alloc[k], pso));
        D3D12_CPU_DESCRIPTOR_HANDLE rt = { rt0.ptr + k * step }; const float bg[4] = { 0.10f, 0.18f, 0.16f, 1 };
        barrier(back[k], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ClearRenderTargetView(rt, bg, 0, NULL); list->ClearDepthStencilView(ds, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, NULL); list->OMSetRenderTargets(1, &rt, FALSE, &ds);
        D3D12_VIEWPORT vp = { 0, 0, WIDTH, HEIGHT, 0, 1 }; D3D12_RECT sc = { 0, 0, WIDTH, HEIGHT }; list->RSSetViewports(1, &vp); list->RSSetScissorRects(1, &sc);
        list->SetGraphicsRootSignature(root); list->SetDescriptorHeaps(1, &sh); list->SetGraphicsRootDescriptorTable(1, sh->GetGPUDescriptorHandleForHeapStart());
        D3D12_VERTEX_BUFFER_VIEW vv = { vb->GetGPUVirtualAddress(), sizeof(vert), 32 }; D3D12_INDEX_BUFFER_VIEW iv = { ib->GetGPUVirtualAddress(), sizeof(index), DXGI_FORMAT_R16_UINT };
        list->IASetVertexBuffers(0, 1, &vv); list->IASetIndexBuffer(&iv); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (UINT n = 0; n < 2; n++) {
            struct { Mat mvp, t; } pc; pc.t = turn((float)frame * 0.03f + 0.6f, n ? -0.5f : 0.5f + (float)frame * 0.011f);
            Mat move = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, n ? 1.1f : -0.6f, n ? -0.5f : 0.1f, n ? 6.2f : 5.0f, 1 } }, pj = { { 1.5f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 100 / 99.f, 1, 0, 0, -100 / 99.f, 0 } };
            pc.mvp = mul(pj, mul(move, pc.t)); UINT at = (k * 2 + n) * 256; memcpy(cm + at, &pc, sizeof(pc)); list->SetGraphicsRootConstantBufferView(0, cb->GetGPUVirtualAddress() + at); list->DrawIndexedInstanced(36, 1, 0, 0, 0);
        }
        if (!frame) { barrier(back[k], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); copy_out(back[k], rb, 2560); barrier(back[k], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT); }
        else barrier(back[k], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        done[k] = run();
        if (!frame) { wait(mark); OK(rb->Map(0, NULL, (void **)&m)); want("nền khung đầu", m[3 * 640 + 3], 0xff292e1a); if (m[240 * 640 + 240] == m[3 * 640 + 3]) { printf("SAI giữa khung không có khối nào\n"); bad++; } rb->Unmap(0, NULL); }
        OK(chain->Present(1, 0)); frame++;
    }
    QueryPerformanceCounter(&t1); wait(mark);
    printf("%s: %d khung, %.1f khung mỗi giây\n", bad ? "SAI" : "đạt", frame, frame / ((double)(t1.QuadPart - t0.QuadPart) / (double)hz.QuadPart)); fflush(stdout);
    return bad ? 1 : 0;
}
