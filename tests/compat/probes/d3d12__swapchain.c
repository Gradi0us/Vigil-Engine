// d3d12:  DXGI flip model với hàng đợi Direct3D 12
#define COBJMACROS
#define INITGUID
#include "../probe.h"
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")

// ==== phần dùng chung của các bộ dò d3d12 (chép vào từng tệp, vì mỗi tệp là một chương trình riêng) ====
#define C(o, m, ...) (o)->lpVtbl->m((o), __VA_ARGS__)
#define C0(o, m) (o)->lpVtbl->m(o)
#define REL(o) do { if (o) { C0(o, Release); (o) = NULL; } } while (0)
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
// Hàm trả struct: tham số ẩn đứng ngay sau This. Ép kiểu để dịch được với mọi bản Windows SDK.
static void res_desc(ID3D12Resource *r, D3D12_RESOURCE_DESC *o) { ((void *(STDMETHODCALLTYPE *)(ID3D12Resource *, D3D12_RESOURCE_DESC *))r->lpVtbl->GetDesc)(r, o); }
static D3D12_CPU_DESCRIPTOR_HANDLE cpu_at(ID3D12DescriptorHeap *h, UINT i) {
    D3D12_CPU_DESCRIPTOR_HANDLE o; D3D12_DESCRIPTOR_HEAP_DESC d; ID3D12Device *v = NULL; o.ptr = 0;
    ((void *(STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_CPU_DESCRIPTOR_HANDLE *))h->lpVtbl->GetCPUDescriptorHandleForHeapStart)(h, &o);
    if (!i) return o;
    ((void *(STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_DESCRIPTOR_HEAP_DESC *))h->lpVtbl->GetDesc)(h, &d);
    C(h, GetDevice, &IID_ID3D12Device, (void **)&v); if (v) { o.ptr += (SIZE_T)i * C(v, GetDescriptorHandleIncrementSize, d.Type); C0(v, Release); }
    return o;
}
static D3D12_GPU_DESCRIPTOR_HANDLE gpu_at(ID3D12DescriptorHeap *h, UINT i) {
    D3D12_GPU_DESCRIPTOR_HANDLE o; D3D12_DESCRIPTOR_HEAP_DESC d; ID3D12Device *v = NULL; o.ptr = 0;
    ((void *(STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_GPU_DESCRIPTOR_HANDLE *))h->lpVtbl->GetGPUDescriptorHandleForHeapStart)(h, &o);
    if (!i) return o;
    ((void *(STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_DESCRIPTOR_HEAP_DESC *))h->lpVtbl->GetDesc)(h, &d);
    C(h, GetDevice, &IID_ID3D12Device, (void **)&v); if (v) { o.ptr += (UINT64)i * C(v, GetDescriptorHandleIncrementSize, d.Type); C0(v, Release); }
    return o;
}

static ID3D12Device *dev; static ID3D12CommandQueue *queue; static ID3D12CommandAllocator *alloc; static ID3D12GraphicsCommandList *cl;
static ID3D12Fence *fence; static HANDLE fence_ev; static UINT64 fence_at;
static ID3D12Device *device_open(void) { // máy không có GPU: thiết bị mặc định đã là WARP; hỏng thì gọi thẳng WARP
    ID3D12Device *d = NULL; IDXGIFactory4 *f = NULL; IDXGIAdapter *a = NULL;
    if (SUCCEEDED(D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&d)) && d) return d;
    if (SUCCEEDED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&f)) && f) {
        if (SUCCEEDED(C(f, EnumWarpAdapter, &IID_IDXGIAdapter, (void **)&a)) && a) { D3D12CreateDevice((IUnknown *)a, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&d); C0(a, Release); }
        C0(f, Release);
    }
    return d;
}
static ID3D12CommandQueue *queue_new(D3D12_COMMAND_LIST_TYPE t) { D3D12_COMMAND_QUEUE_DESC d; ID3D12CommandQueue *q = NULL; memset(&d, 0, sizeof d); d.Type = t; C(dev, CreateCommandQueue, &d, &IID_ID3D12CommandQueue, (void **)&q); return q; }
static int gpu_init(void) {
    if (cl) return 1;
    if (!dev && !(dev = device_open())) { P_SKIP("device"); return 0; }
    queue = queue_new(D3D12_COMMAND_LIST_TYPE_DIRECT); fence_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&fence);
    C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&alloc);
    if (queue && fence && alloc) C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, NULL, &IID_ID3D12GraphicsCommandList, (void **)&cl);
    if (!cl) { P_SKIP("device"); return 0; }
    return 1;
}
static int queue_wait(ID3D12CommandQueue *q) { // chờ hàng đợi xong, tối đa 10 giây
    if (FAILED(C(q, Signal, fence, ++fence_at))) return 0;
    if (C0(fence, GetCompletedValue) >= fence_at) return 1;
    if (FAILED(C(fence, SetEventOnCompletion, fence_at, fence_ev))) return 0;
    return WaitForSingleObject(fence_ev, 10000) == WAIT_OBJECT_0;
}
static HRESULT gpu_run(void) { // đóng, chạy, chờ, mở lại danh sách chung; trả kết quả của Close
    HRESULT hr = C0(cl, Close);
    if (SUCCEEDED(hr)) { ID3D12CommandList *l = (ID3D12CommandList *)cl; C(queue, ExecuteCommandLists, 1, &l); }
    if (!queue_wait(queue)) printf("gpu wait = timeout\n");
    C0(alloc, Reset);
    if (FAILED(C(cl, Reset, alloc, NULL))) { REL(cl); C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, NULL, &IID_ID3D12GraphicsCommandList, (void **)&cl); }
    return hr;
}
static D3D12_HEAP_PROPERTIES heap_props(D3D12_HEAP_TYPE t) { D3D12_HEAP_PROPERTIES p; memset(&p, 0, sizeof p); p.Type = t; return p; }
static D3D12_RESOURCE_DESC buf_desc(UINT64 size, D3D12_RESOURCE_FLAGS f) {
    D3D12_RESOURCE_DESC d; memset(&d, 0, sizeof d); d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = size; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags = f; return d;
}
static D3D12_RESOURCE_DESC tex_desc(DXGI_FORMAT f, UINT w, UINT h, UINT layers, UINT mips, D3D12_RESOURCE_FLAGS flags) {
    D3D12_RESOURCE_DESC d; memset(&d, 0, sizeof d); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = (UINT16)layers; d.MipLevels = (UINT16)mips; d.Format = f; d.SampleDesc.Count = 1; d.Flags = flags; return d;
}
static ID3D12Resource *res_new(D3D12_HEAP_TYPE t, const D3D12_RESOURCE_DESC *d, D3D12_RESOURCE_STATES s, const D3D12_CLEAR_VALUE *v) {
    ID3D12Resource *r = NULL; D3D12_HEAP_PROPERTIES p = heap_props(t); HRESULT hr = C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, d, s, v, &IID_ID3D12Resource, (void **)&r);
    if (FAILED(hr)) { printf("res_new = 0x%08lx\n", (unsigned long)hr); return NULL; } return r;
}
static ID3D12Resource *buf_new(D3D12_HEAP_TYPE t, UINT64 size, D3D12_RESOURCE_FLAGS f) {
    D3D12_RESOURCE_DESC d = buf_desc(size, f); return res_new(t, &d, t == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : t == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON, NULL);
}
static ID3D12Resource *upload_new(const void *p, UINT64 size) { ID3D12Resource *r = buf_new(D3D12_HEAP_TYPE_UPLOAD, size, D3D12_RESOURCE_FLAG_NONE); void *m = NULL; if (r && SUCCEEDED(C(r, Map, 0, NULL, &m)) && m) { if (p) memcpy(m, p, (size_t)size); C(r, Unmap, 0, NULL); } return r; }
static void barrier_on(ID3D12GraphicsCommandList *l, ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER q; if (a == b) return; memset(&q, 0, sizeof q); q.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; q.Transition.pResource = r; q.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; q.Transition.StateBefore = a; q.Transition.StateAfter = b; C(l, ResourceBarrier, 1, &q);
}
static void barrier(ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { barrier_on(cl, r, a, b); }
static void uav_barrier(ID3D12Resource *r) { D3D12_RESOURCE_BARRIER q; memset(&q, 0, sizeof q); q.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; q.UAV.pResource = r; C(cl, ResourceBarrier, 1, &q); }
// Đọc buffer về CPU. st: trạng thái lúc này; chạy xong buffer tự về COMMON.
static int buf_read(ID3D12Resource *r, D3D12_RESOURCE_STATES st, void *out, UINT64 size) {
    ID3D12Resource *b = buf_new(D3D12_HEAP_TYPE_READBACK, size, D3D12_RESOURCE_FLAG_NONE); void *m = NULL; HRESULT hr; memset(out, 0xEE, (size_t)size); if (!b) return 0;
    barrier(r, st, D3D12_RESOURCE_STATE_COPY_SOURCE); C(cl, CopyBufferRegion, b, 0, r, 0, size); hr = gpu_run();
    if (SUCCEEDED(hr) && SUCCEEDED(C(b, Map, 0, NULL, &m)) && m) { memcpy(out, m, (size_t)size); C(b, Unmap, 0, NULL); } else printf("buf_read = 0x%08lx\n", (unsigned long)hr);
    C0(b, Release); return SUCCEEDED(hr);
}
// Đọc một subresource về CPU, các hàng xếp khít nhau.
static int tex_read(ID3D12Resource *r, UINT sub, D3D12_RESOURCE_STATES st, void *out, size_t cap) {
    D3D12_RESOURCE_DESC d; D3D12_PLACED_SUBRESOURCE_FOOTPRINT f; UINT rows = 0, y, z; UINT64 line = 0, total = 0; D3D12_TEXTURE_COPY_LOCATION a, b; ID3D12Resource *q; unsigned char *m = NULL; HRESULT hr; size_t at = 0;
    memset(out, 0xEE, cap); res_desc(r, &d); C(dev, GetCopyableFootprints, &d, sub, 1, 0, &f, &rows, &line, &total); if (total == ~0ull || !(q = buf_new(D3D12_HEAP_TYPE_READBACK, total, D3D12_RESOURCE_FLAG_NONE))) return 0;
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); a.pResource = q; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint = f; b.pResource = r; b.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; b.SubresourceIndex = sub;
    barrier(r, st, D3D12_RESOURCE_STATE_COPY_SOURCE); C(cl, CopyTextureRegion, &a, 0, 0, 0, &b, NULL); barrier(r, D3D12_RESOURCE_STATE_COPY_SOURCE, st); hr = gpu_run();
    if (SUCCEEDED(hr) && SUCCEEDED(C(q, Map, 0, NULL, (void **)&m)) && m) {
        for (z = 0; z < f.Footprint.Depth; z++) for (y = 0; y < rows; y++) if (at + line <= cap) { memcpy((char *)out + at, m + (size_t)z * rows * f.Footprint.RowPitch + (size_t)y * f.Footprint.RowPitch, (size_t)line); at += (size_t)line; }
        C(q, Unmap, 0, NULL);
    } else printf("tex_read = 0x%08lx\n", (unsigned long)hr);
    C0(q, Release); return SUCCEEDED(hr);
}
static ID3DBlob *hlsl(const char *src, const char *entry, const char *target) {
    ID3DBlob *b = NULL, *e = NULL; HRESULT hr = D3DCompile(src, strlen(src), NULL, NULL, NULL, entry, target, strstr(src, "[] :") ? D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES : 0, 0, &b, &e);
    if (FAILED(hr)) printf("compile %s %s = 0x%08lx\n", entry, target, (unsigned long)hr); REL(e); return b;
}
static D3D12_ROOT_PARAMETER rp_const(UINT reg, UINT n) { D3D12_ROOT_PARAMETER p; memset(&p, 0, sizeof p); p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p.Constants.ShaderRegister = reg; p.Constants.Num32BitValues = n; return p; }
static D3D12_ROOT_PARAMETER rp_addr(D3D12_ROOT_PARAMETER_TYPE t, UINT reg) { D3D12_ROOT_PARAMETER p; memset(&p, 0, sizeof p); p.ParameterType = t; p.Descriptor.ShaderRegister = reg; return p; }
static D3D12_ROOT_PARAMETER rp_table(const D3D12_DESCRIPTOR_RANGE *r, UINT n) { D3D12_ROOT_PARAMETER p; memset(&p, 0, sizeof p); p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p.DescriptorTable.NumDescriptorRanges = n; p.DescriptorTable.pDescriptorRanges = r; return p; }
static D3D12_DESCRIPTOR_RANGE dr(D3D12_DESCRIPTOR_RANGE_TYPE t, UINT n, UINT reg) { D3D12_DESCRIPTOR_RANGE r; memset(&r, 0, sizeof r); r.RangeType = t; r.NumDescriptors = n; r.BaseShaderRegister = reg; r.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND; return r; }
static ID3D12RootSignature *root_new(const D3D12_ROOT_PARAMETER *p, UINT np, const D3D12_STATIC_SAMPLER_DESC *s, UINT ns, D3D12_ROOT_SIGNATURE_FLAGS f) {
    D3D12_ROOT_SIGNATURE_DESC d; ID3DBlob *b = NULL, *e = NULL; ID3D12RootSignature *r = NULL; HRESULT hr; d.NumParameters = np; d.pParameters = p; d.NumStaticSamplers = ns; d.pStaticSamplers = s; d.Flags = f;
    hr = D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e); if (SUCCEEDED(hr)) hr = C(dev, CreateRootSignature, 0, C0(b, GetBufferPointer), C0(b, GetBufferSize), &IID_ID3D12RootSignature, (void **)&r);
    if (FAILED(hr)) printf("root_new = 0x%08lx\n", (unsigned long)hr); REL(b); REL(e); return r;
}
static ID3D12PipelineState *cs_new(ID3D12RootSignature *root, const char *src, const char *target) {
    D3D12_COMPUTE_PIPELINE_STATE_DESC d; ID3DBlob *b = hlsl(src, "main", target); ID3D12PipelineState *p = NULL; HRESULT hr; if (!b) return NULL; memset(&d, 0, sizeof d); d.pRootSignature = root; d.CS.pShaderBytecode = C0(b, GetBufferPointer); d.CS.BytecodeLength = C0(b, GetBufferSize);
    hr = C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&p); if (FAILED(hr)) printf("cs_new = 0x%08lx\n", (unsigned long)hr); C0(b, Release); return p;
}
static void gfx_desc(D3D12_GRAPHICS_PIPELINE_STATE_DESC *d, ID3D12RootSignature *root, ID3DBlob *vs, ID3DBlob *ps, DXGI_FORMAT fmt) { // trạng thái mặc định của D3D12, không cắt mặt, không chiều sâu
    int i; memset(d, 0, sizeof *d); d->pRootSignature = root;
    if (vs) { d->VS.pShaderBytecode = C0(vs, GetBufferPointer); d->VS.BytecodeLength = C0(vs, GetBufferSize); }
    if (ps) { d->PS.pShaderBytecode = C0(ps, GetBufferPointer); d->PS.BytecodeLength = C0(ps, GetBufferSize); }
    for (i = 0; i < 8; i++) { D3D12_RENDER_TARGET_BLEND_DESC *b = &d->BlendState.RenderTarget[i]; b->SrcBlend = b->SrcBlendAlpha = D3D12_BLEND_ONE; b->DestBlend = b->DestBlendAlpha = D3D12_BLEND_ZERO; b->BlendOp = b->BlendOpAlpha = D3D12_BLEND_OP_ADD; b->LogicOp = D3D12_LOGIC_OP_NOOP; b->RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL; }
    d->SampleMask = 0xffffffffu; d->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d->RasterizerState.CullMode = D3D12_CULL_MODE_NONE; d->RasterizerState.DepthClipEnable = TRUE;
    d->DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL; d->DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS; d->DepthStencilState.StencilReadMask = d->DepthStencilState.StencilWriteMask = 0xff;
    d->DepthStencilState.FrontFace.StencilFailOp = d->DepthStencilState.FrontFace.StencilDepthFailOp = d->DepthStencilState.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP; d->DepthStencilState.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS; d->DepthStencilState.BackFace = d->DepthStencilState.FrontFace;
    d->PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; if (fmt != DXGI_FORMAT_UNKNOWN) { d->NumRenderTargets = 1; d->RTVFormats[0] = fmt; } d->SampleDesc.Count = 1;
}
static ID3D12PipelineState *gfx_new(const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d) { ID3D12PipelineState *p = NULL; HRESULT hr = C(dev, CreateGraphicsPipelineState, d, &IID_ID3D12PipelineState, (void **)&p); if (FAILED(hr)) printf("gfx_new = 0x%08lx\n", (unsigned long)hr); return p; }
static ID3D12DescriptorHeap *heap_new(D3D12_DESCRIPTOR_HEAP_TYPE t, UINT n, int visible) { D3D12_DESCRIPTOR_HEAP_DESC d; ID3D12DescriptorHeap *h = NULL; memset(&d, 0, sizeof d); d.Type = t; d.NumDescriptors = n; d.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE; C(dev, CreateDescriptorHeap, &d, &IID_ID3D12DescriptorHeap, (void **)&h); return h; }
static ULONG refs(void *o) { IUnknown *u = (IUnknown *)o; if (!u) return 0; C0(u, AddRef); return C0(u, Release); }
static void view_set(UINT w, UINT h) { D3D12_VIEWPORT v; D3D12_RECT s; v.TopLeftX = v.TopLeftY = 0; v.Width = (float)w; v.Height = (float)h; v.MinDepth = 0; v.MaxDepth = 1; s.left = s.top = 0; s.right = (LONG)w; s.bottom = (LONG)h; C(cl, RSSetViewports, 1, &v); C(cl, RSSetScissorRects, 1, &s); }
static char nm_[64][96]; static int nm_i; // tên dòng ghép từ hai mảnh
static const char *nm(const char *a, const char *b) { char *o = nm_[nm_i++ & 63]; _snprintf(o, 95, "%s %s", a, b); o[95] = 0; return o; }
static const char *nmi(const char *a, int i) { char *o = nm_[nm_i++ & 63]; _snprintf(o, 95, "%s %d", a, i); o[95] = 0; return o; }
// ==== hết phần dùng chung ====

static HWND wnd_; static IDXGIFactory4 *f_;
static int init(void) {
    WNDCLASSW c; if (!gpu_init()) return 0; if (wnd_) return 1; memset(&c, 0, sizeof c); c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(NULL); c.lpszClassName = L"VigilProbeSwap"; RegisterClassW(&c);
    wnd_ = CreateWindowExW(0, c.lpszClassName, L"swap", WS_POPUP | WS_VISIBLE, 20, 20, 320, 200, NULL, NULL, c.hInstance, NULL); if (!wnd_ || FAILED(CreateDXGIFactory2(0, &IID_IDXGIFactory4, (void **)&f_))) { P_SKIP("window"); return 0; } ShowWindow(wnd_, SW_SHOW); return 1;
}
static void pump(void) { MSG m; while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static DXGI_SWAP_CHAIN_DESC1 desc(UINT w, UINT h, UINT n) { DXGI_SWAP_CHAIN_DESC1 d; memset(&d, 0, sizeof d); d.Width = w; d.Height = h; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.BufferCount = n; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; return d; }
static IDXGISwapChain3 *make(const char *n, IUnknown *q, const DXGI_SWAP_CHAIN_DESC1 *d) { IDXGISwapChain1 *s = NULL; IDXGISwapChain3 *t = NULL; HRESULT hr = C(f_, CreateSwapChainForHwnd, q, wnd_, d, NULL, NULL, &s); P_HR(n, hr); if (FAILED(hr) || !s) return NULL; C(s, QueryInterface, &IID_IDXGISwapChain3, (void **)&t); C0(s, Release); return t; }
static void end(IDXGISwapChain3 *s) { queue_wait(queue); REL(s); pump(); }
static void s_errors(void) {
    static const struct { const char *n; int fmt, count, effect, samples, usage; UINT flags; } t[] = { { "one buffer", 28, 1, 4, 1, 0x20, 0 }, { "17 buffers", 28, 17, 4, 1, 0x20, 0 }, { "blt discard", 28, 2, 0, 1, 0x20, 0 }, { "blt sequential", 28, 2, 1, 1, 0x20, 0 }, { "effect 2", 28, 2, 2, 1, 0x20, 0 }, { "msaa", 28, 2, 4, 4, 0x20, 0 }, { "samples 0", 28, 2, 4, 0, 0x20, 0 }, { "srgb", 29, 2, 4, 1, 0x20, 0 }, { "typeless", 27, 2, 4, 1, 0x20, 0 }, { "bgra", 87, 2, 4, 1, 0x20, 0 }, { "rgb10a2", 24, 2, 4, 1, 0x20, 0 }, { "rgba16f", 10, 2, 4, 1, 0x20, 0 }, { "r8", 61, 2, 4, 1, 0x20, 0 }, { "bgrx", 88, 2, 4, 1, 0x20, 0 }, { "flip sequential", 28, 2, 3, 1, 0x20, 0 }, { "usage 0", 28, 2, 4, 1, 0, 0 }, { "usage uav", 28, 2, 4, 1, 0x420, 0 }, { "mode switch", 28, 2, 4, 1, 0x20, 2 }, { "waitable", 28, 2, 4, 1, 0x20, 0x40 }, { "16 buffers", 28, 16, 4, 1, 0x20, 0 } };
    int i; DXGI_SWAP_CHAIN_DESC1 d; IDXGISwapChain3 *s; IDXGISwapChain1 *o = NULL; if (!init()) return;
    for (i = 0; i < COUNT(t); i++) { d = desc(64, 64, (UINT)t[i].count); d.Format = (DXGI_FORMAT)t[i].fmt; d.SwapEffect = (DXGI_SWAP_EFFECT)t[i].effect; d.SampleDesc.Count = (UINT)t[i].samples; d.BufferUsage = (DXGI_USAGE)t[i].usage; d.Flags = t[i].flags; s = make(t[i].n, (IUnknown *)queue, &d); if (s) end(s); }
    d = desc(64, 64, 2); s = make("device instead of queue", (IUnknown *)dev, &d); if (s) end(s); { ID3D12CommandQueue *q = queue_new(D3D12_COMMAND_LIST_TYPE_COMPUTE); if (q) { s = make("compute queue", (IUnknown *)q, &d); if (s) end(s); C0(q, Release); } q = queue_new(D3D12_COMMAND_LIST_TYPE_COPY); if (q) { s = make("copy queue", (IUnknown *)q, &d); if (s) end(s); C0(q, Release); } } P_HR("bad window", C(f_, CreateSwapChainForHwnd, (IUnknown *)queue, (HWND)(size_t)0x7ffe, &d, NULL, NULL, &o)); REL(o);
}
static void s_buffers(void) {
    DXGI_SWAP_CHAIN_DESC1 d, g; IDXGISwapChain3 *s; ID3D12Resource *b[3] = { 0 }, *c = NULL; D3D12_RESOURCE_DESC r; int i; void *o; ULONG q; if (!init()) return; q = refs(queue); d = desc(0, 0, 3); s = make("create", (IUnknown *)queue, &d); if (!s) return; P_NUM("queue kept", refs(queue) > q); memset(&g, 0, sizeof g); P_HR("desc", C(s, GetDesc1, &g)); printf("desc1 = %ux%u fmt %u stereo %d samples %u usage %x count %u scaling %d effect %d alpha %d flags %u\n", g.Width, g.Height, (UINT)g.Format, g.Stereo, g.SampleDesc.Count, (UINT)g.BufferUsage, g.BufferCount, (int)g.Scaling, (int)g.SwapEffect, (int)g.AlphaMode, g.Flags);
    for (i = 0; i < 3; i++) P_HR(nmi("buffer", i), C(s, GetBuffer, i, &IID_ID3D12Resource, (void **)&b[i])); if (!b[0] || !b[1] || !b[2]) return; P_NUM("distinct", b[0] != b[1] && b[1] != b[2]); C(s, GetBuffer, 0, &IID_ID3D12Resource, (void **)&c); P_NUM("same twice", c == b[0]); REL(c); o = (void *)(size_t)1; P_HR("buffer 3", C(s, GetBuffer, 3, &IID_ID3D12Resource, (void **)&c)); P_HR("buffer wrong iid", C(s, GetBuffer, 0, &IID_ID3D12Fence, &o)); res_desc(b[0], &r); printf("buffer desc = dim %d align %lld %lldx%u layers %u mips %u fmt %u samples %u layout %d flags %u\n", (int)r.Dimension, (long long)r.Alignment, (long long)r.Width, r.Height, r.DepthOrArraySize, r.MipLevels, (UINT)r.Format, r.SampleDesc.Count, (int)r.Layout, (UINT)r.Flags); { D3D12_HEAP_PROPERTIES p; D3D12_HEAP_FLAGS f; P_HR("heap props", C(b[0], GetHeapProperties, &p, &f)); P_NUM("heap type", p.Type); P_NUM("heap flags", f); }
    { ID3D12CommandQueue *k = NULL; ID3D12Device *v = NULL; P_HR("get queue", C(s, GetDevice, &IID_ID3D12CommandQueue, (void **)&k)); P_NUM("queue same", k == queue); REL(k); P_HR("get device", C(s, GetDevice, &IID_ID3D12Device, (void **)&v)); P_NUM("device same", v == dev); REL(v); } P_NUM("index", C0(s, GetCurrentBackBufferIndex)); P_HR("resize while held", C(s, ResizeBuffers, 0, 100, 80, DXGI_FORMAT_UNKNOWN, 0)); for (i = 0; i < 3; i++) REL(b[i]); P_HR("resize free", C(s, ResizeBuffers, 0, 100, 80, DXGI_FORMAT_UNKNOWN, 0)); C(s, GetDesc1, &g); P_NUM("width", g.Width); P_NUM("count", g.BufferCount); P_HR("resize format", C(s, ResizeBuffers, 2, 0, 0, DXGI_FORMAT_R10G10B10A2_UNORM, 0)); C(s, GetDesc1, &g); P_NUM("width window", g.Width); P_NUM("new count", g.BufferCount); P_NUM("new format", g.Format); P_NUM("index after", C0(s, GetCurrentBackBufferIndex)); P_HR("resize one", C(s, ResizeBuffers, 1, 64, 64, DXGI_FORMAT_UNKNOWN, 0)); P_HR("resize srgb", C(s, ResizeBuffers, 2, 64, 64, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 0)); P_HR("resize add tearing", C(s, ResizeBuffers, 2, 64, 64, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)); P_HR("resize add waitable", C(s, ResizeBuffers, 2, 64, 64, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)); end(s);
}
static void s_present(void) { // vòng khung hình thật: rào, xoá, đưa lên màn hình, đếm chỉ số; mọi lần trình không được lỗi
    DXGI_SWAP_CHAIN_DESC1 d; IDXGISwapChain3 *s; ID3D12Resource *b[3]; ID3D12DescriptorHeap *h; D3D12_RENDER_TARGET_VIEW_DESC v; int i, order = 0, bad = 0; UINT n = 0, px[16], *all; float c[4] = { 1, 0, 0, 1 }; if (!init()) return; d = desc(64, 48, 3); s = make("create", (IUnknown *)queue, &d); h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 3, 0); if (!s || !h) return; memset(&v, 0, sizeof v); v.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D; for (i = 0; i < 3; i++) { if (FAILED(C(s, GetBuffer, i, &IID_ID3D12Resource, (void **)&b[i]))) return; C(dev, CreateRenderTargetView, b[i], &v, cpu_at(h, i)); }
    for (i = 0; i < 9; i++) { UINT k = C0(s, GetCurrentBackBufferIndex); HRESULT hr; if (k > 2) { P_NUM("bad index", k); break; } order = order * 10 + (int)k; barrier(b[k], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET); C(cl, ClearRenderTargetView, cpu_at(h, k), c, 0, NULL); barrier(b[k], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT); if (FAILED(gpu_run())) bad++; hr = C(s, Present, i & 1, 0); if (FAILED(hr)) { P_HR("present", hr); bad++; } pump(); } P_NUM("order", order); P_NUM("failures", bad); P_HR("count hr", C(s, GetLastPresentCount, &n)); P_NUM("count", n); all = (UINT *)malloc(64 * 48 * 4); if (all) { UINT k = C0(s, GetCurrentBackBufferIndex); barrier(b[k], D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET); C(cl, ClearRenderTargetView, cpu_at(h, k), c, 0, NULL); tex_read(b[k], 0, D3D12_RESOURCE_STATE_RENDER_TARGET, all, 64 * 48 * 4); memcpy(px, all + 100, 4); P_HR("back buffer pixel", px[0]); barrier(b[k], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT); gpu_run(); free(all); }
    P_HR("interval 5", C(s, Present, 5, 0)); P_HR("tearing without flag", C(s, Present, 0, DXGI_PRESENT_ALLOW_TEARING)); { DXGI_PRESENT_PARAMETERS p; memset(&p, 0, sizeof p); P_NUM("present1 fails", FAILED(C(s, Present1, 0, 0, &p))); } P_HR("removed", C0(dev, GetDeviceRemovedReason)); queue_wait(queue); for (i = 0; i < 3; i++) REL(b[i]); REL(h); end(s);
}
static void s_options(void) { // hàng chờ, độ trễ, không gian màu, xé hình
    DXGI_SWAP_CHAIN_DESC1 d; IDXGISwapChain3 *s; IDXGIFactory5 *f5 = NULL; BOOL tear = 0; UINT x = 99; HANDLE w; int i; if (!init()) return; if (SUCCEEDED(C(f_, QueryInterface, &IID_IDXGIFactory5, (void **)&f5))) { P_HR("tearing query", C(f5, CheckFeatureSupport, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tear, sizeof tear)); P_HR("tearing query size", C(f5, CheckFeatureSupport, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tear, 1)); C0(f5, Release); }
    d = desc(64, 64, 2); s = make("plain", (IUnknown *)queue, &d); if (s) { P_HR("latency without waitable", C(s, SetMaximumFrameLatency, 2)); P_HR("latency get without", C(s, GetMaximumFrameLatency, &x)); P_NUM("waitable null", C0(s, GetFrameLatencyWaitableObject) == NULL); for (i = 0; i < 2; i++) { static const int cs[] = { 0, 12 }; x = 99; P_HR(nmi("color support", cs[i]), C(s, CheckColorSpaceSupport, (DXGI_COLOR_SPACE_TYPE)cs[i], &x)); if (!i) P_NUM("color flags", x & 1); } P_HR("color srgb", C(s, SetColorSpace1, (DXGI_COLOR_SPACE_TYPE)0)); P_HR("color bad", C(s, SetColorSpace1, (DXGI_COLOR_SPACE_TYPE)200)); P_HR("source size", C(s, SetSourceSize, 32, 32)); P_HR("source too big", C(s, SetSourceSize, 100, 32)); end(s); }
    d.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT; s = make("waitable", (IUnknown *)queue, &d); if (s) { P_HR("latency get", C(s, GetMaximumFrameLatency, &x)); P_NUM("latency default", x); w = C0(s, GetFrameLatencyWaitableObject); P_NUM("waitable set", w != NULL); P_NUM("first wait", WaitForSingleObject(w, 1000)); P_NUM("second wait", WaitForSingleObject(w, 0)); P_HR("latency 2", C(s, SetMaximumFrameLatency, 2)); P_NUM("raised", WaitForSingleObject(w, 500)); P_HR("latency 0", C(s, SetMaximumFrameLatency, 0)); P_HR("latency 17", C(s, SetMaximumFrameLatency, 17)); P_HR("resize drops flag", C(s, ResizeBuffers, 2, 32, 32, DXGI_FORMAT_UNKNOWN, 0)); P_HR("resize keeps flag", C(s, ResizeBuffers, 2, 32, 32, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)); if (w) CloseHandle(w); end(s); }
    if (tear) { d.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING; s = make("tearing", (IUnknown *)queue, &d); if (s) { P_NUM("tearing present fails", FAILED(C(s, Present, 0, DXGI_PRESENT_ALLOW_TEARING))); P_HR("tearing with interval", C(s, Present, 1, DXGI_PRESENT_ALLOW_TEARING)); end(s); } }
}
static void s_queues1(void) { // ResizeBuffers1 với hàng đợi riêng cho từng ảnh nền
    DXGI_SWAP_CHAIN_DESC1 d; IDXGISwapChain3 *s; UINT m[2] = { 1, 1 }; IUnknown *q[2]; if (!init()) return; d = desc(64, 64, 2); s = make("create", (IUnknown *)queue, &d); if (!s) return; q[0] = q[1] = (IUnknown *)queue; P_HR("resize1", C(s, ResizeBuffers1, 2, 48, 48, DXGI_FORMAT_UNKNOWN, 0, m, q)); C(s, GetDesc1, &d); P_NUM("width", d.Width); P_NUM("present fails", FAILED(C(s, Present, 0, 0))); P_NUM("index", C0(s, GetCurrentBackBufferIndex)); end(s);
}
PROBE_MAIN({ "errors", s_errors }, { "buffers", s_buffers }, { "present", s_present }, { "options", s_options }, { "resize1", s_queues1 })
