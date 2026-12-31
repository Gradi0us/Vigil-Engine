// d3d12:  hàng đợi, allocator, danh sách lệnh, bundle và các lỗi trạng thái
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

static void s_queue(void) {
    static const struct { const char *n; int type, prio; UINT flags, node; } t[] = { { "direct", 0, 0, 0, 0 }, { "compute", 2, 0, 0, 0 }, { "copy", 3, 0, 0, 0 }, { "high", 0, 100, 0, 0 }, { "no timeout", 0, 0, 1, 0 }, { "node 1", 0, 0, 0, 1 }, { "bundle", 1, 0, 0, 0 }, { "type 99", 99, 0, 0, 0 }, { "node 2", 0, 0, 0, 2 }, { "prio 55", 0, 55, 0, 0 } };
    int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { D3D12_COMMAND_QUEUE_DESC d, o; ID3D12CommandQueue *q = NULL; HRESULT hr; memset(&d, 0, sizeof d); d.Type = (D3D12_COMMAND_LIST_TYPE)t[i].type; d.Priority = t[i].prio; d.Flags = (D3D12_COMMAND_QUEUE_FLAGS)t[i].flags; d.NodeMask = t[i].node;
        hr = C(dev, CreateCommandQueue, &d, &IID_ID3D12CommandQueue, (void **)&q); P_HR(t[i].n, hr); if (FAILED(hr) || !q) { P_NUM(nm(t[i].n, "null"), q == NULL); continue; }
        memset(&o, 0xEE, sizeof o); ((void *(STDMETHODCALLTYPE *)(ID3D12CommandQueue *, D3D12_COMMAND_QUEUE_DESC *))q->lpVtbl->GetDesc)(q, &o); P_NUM(nm(t[i].n, "type"), o.Type); P_NUM(nm(t[i].n, "prio"), o.Priority); P_NUM(nm(t[i].n, "flags"), o.Flags); P_NUM(nm(t[i].n, "node"), o.NodeMask); P_NUM(nm(t[i].n, "refs"), refs(q)); C0(q, Release); }
}
static void s_queue_time(void) {
    UINT64 f = 0, a = 0, b = 0, a2 = 0, b2 = 0; LARGE_INTEGER q; if (!gpu_init()) return;
    P_HR("frequency", C(queue, GetTimestampFrequency, &f)); P_NUM("frequency > 0", f > 0); P_HR("calibration", C(queue, GetClockCalibration, &a, &b)); QueryPerformanceCounter(&q); P_NUM("cpu near qpc", (UINT64)q.QuadPart >= b && (UINT64)q.QuadPart - b < (UINT64)1 << 34);
    Sleep(20); P_HR("calibration 2", C(queue, GetClockCalibration, &a2, &b2)); P_NUM("gpu clock moves", a2 > a); P_NUM("cpu clock moves", b2 > b);
}
static void s_allocator(void) {
    static const int t[] = { 0, 1, 2, 3, 77 }; int i, k; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { ID3D12CommandAllocator *a = NULL; P_HR(nmi("type", t[i]), C(dev, CreateCommandAllocator, (D3D12_COMMAND_LIST_TYPE)t[i], &IID_ID3D12CommandAllocator, (void **)&a)); if (!a) continue; P_HR(nmi("fresh reset", t[i]), C0(a, Reset));
        for (k = 0; k < 4; k++) { ID3D12GraphicsCommandList *l = NULL; char n[48]; sprintf(n, "alloc %d list %d", t[i], k); P_HR(n, C(dev, CreateCommandList, 0, (D3D12_COMMAND_LIST_TYPE)k, a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&l)); if (l) { P_NUM(nm(n, "gettype"), C0(l, GetType)); C0(l, Close); C0(l, Release); } }
        C0(a, Release); }
    { ID3D12GraphicsCommandList *l = NULL; P_HR("list null allocator", C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, NULL, NULL, &IID_ID3D12GraphicsCommandList, (void **)&l)); REL(l); }
}
static void s_list_state(void) {
    ID3D12CommandAllocator *a = NULL, *b = NULL; ID3D12GraphicsCommandList *l = NULL, *m = NULL; if (!gpu_init()) return;
    C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&a); C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&b); if (!a || !b) return;
    P_HR("create", C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&l)); if (!l) return;
    P_NUM("list refs", refs(l)); P_NUM("allocator refs", refs(a));
    P_HR("reset while open", C(l, Reset, a, NULL)); P_HR("allocator reset while recording", C0(a, Reset));
    P_HR("second list same allocator", C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&m)); if (m) { C0(m, Close); REL(m); }
    P_HR("close", C0(l, Close)); P_HR("close twice", C0(l, Close)); P_HR("close three", C0(l, Close));
    P_HR("allocator reset closed", C0(a, Reset)); P_HR("reset", C(l, Reset, a, NULL)); P_HR("close after reset", C0(l, Close));
    P_HR("reset other allocator", C(l, Reset, b, NULL)); P_HR("first allocator free", C0(a, Reset)); P_HR("close other", C0(l, Close));
    P_HR("reset null allocator", C(l, Reset, NULL, NULL)); P_HR("reset ok after null", C(l, Reset, a, NULL)); P_HR("close end", C0(l, Close));
    { ID3D12CommandAllocator *q = NULL; C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_COMPUTE, &IID_ID3D12CommandAllocator, (void **)&q); if (q) { P_HR("reset wrong allocator type", C(l, Reset, q, NULL)); C0(l, Close); C0(q, Release); } }
    C0(l, Release); C0(a, Release); C0(b, Release);
}
static void s_list1(void) { // CreateCommandList1: sinh ra đã đóng
    ID3D12Device4 *d = NULL; ID3D12GraphicsCommandList *l = NULL; int i; if (!gpu_init()) return; if (FAILED(C(dev, QueryInterface, &IID_ID3D12Device4, (void **)&d))) { P_SKIP("device4"); return; }
    P_HR("create", C(d, CreateCommandList1, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_FLAG_NONE, &IID_ID3D12GraphicsCommandList, (void **)&l)); if (l) { P_HR("close when closed", C0(l, Close)); C0(cl, Close); C0(alloc, Reset); P_HR("reset", C(l, Reset, alloc, NULL)); P_HR("close", C0(l, Close)); REL(l); C0(alloc, Reset); C(cl, Reset, alloc, NULL); }
    for (i = 0; i < 4; i++) { P_HR(nmi("create type", i), C(d, CreateCommandList1, 0, (D3D12_COMMAND_LIST_TYPE)i, D3D12_COMMAND_LIST_FLAG_NONE, &IID_ID3D12GraphicsCommandList, (void **)&l)); REL(l); }
    P_HR("bad flags", C(d, CreateCommandList1, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, (D3D12_COMMAND_LIST_FLAGS)0x80, &IID_ID3D12GraphicsCommandList, (void **)&l)); REL(l); C0(d, Release);
}
static void s_list_interfaces(void) {
    static const struct { const char *n; GUID g; } t[] = { { "ID3D12CommandList", { 0x7116d91c, 0xe7e4, 0x47ce, { 0xb8, 0xc6, 0xec, 0x81, 0x68, 0xf4, 0x37, 0xe5 } } }, { "List1", { 0x553103fb, 0x1fe7, 0x4557, { 0xbb, 0x38, 0x94, 0x6d, 0x7d, 0x0e, 0x7c, 0xa7 } } }, { "List2", { 0x38c3e585, 0xff17, 0x412c, { 0x91, 0x50, 0x4f, 0xc6, 0xf9, 0xd7, 0x2a, 0x28 } } }, { "List3", { 0x6fda83a7, 0xb84c, 0x4e38, { 0x9a, 0xc8, 0xc7, 0xbd, 0x22, 0x01, 0x6b, 0x3d } } }, { "List4", { 0x8754318e, 0xd3a9, 0x4541, { 0x98, 0xcf, 0x64, 0x5b, 0x50, 0xdc, 0x48, 0x74 } } }, { "List5", { 0x55050859, 0x4024, 0x474c, { 0x87, 0xf5, 0x64, 0x72, 0xea, 0xee, 0x44, 0xea } } }, { "List6", { 0xc3827890, 0xe548, 0x4cfa, { 0x96, 0xcf, 0x56, 0x89, 0xa9, 0x37, 0x0f, 0x80 } } }, { "List7", { 0xdd171223, 0x8b61, 0x4769, { 0x90, 0xe3, 0x16, 0x0c, 0xcd, 0xe4, 0xe2, 0xc1 } } }, { "List8", { 0xee936ef9, 0x599d, 0x4d28, { 0x93, 0x8e, 0x23, 0xc4, 0xad, 0x05, 0xce, 0x51 } } } };
    int i; if (!gpu_init()) return; for (i = 0; i < COUNT(t); i++) { void *o = NULL; P_HR(t[i].n, C(cl, QueryInterface, &t[i].g, &o)); if (o) C0((IUnknown *)o, Release); }
}
static void s_in_flight(void) { // hàng đợi bị giữ bằng một fence CPU: danh sách chắc chắn chưa chạy xong
    ID3D12Fence *hold = NULL; ID3D12CommandAllocator *a = NULL, *b = NULL; ID3D12CommandList *l; ID3D12Resource *src, *dst; UINT v[4] = { 1, 2, 3, 4 }, *m = NULL; if (!gpu_init()) return;
    C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&hold); C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&b); C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&a);
    src = upload_new(v, 16); dst = buf_new(D3D12_HEAP_TYPE_READBACK, 16, D3D12_RESOURCE_FLAG_NONE); if (!hold || !a || !b || !src || !dst) return;
    C0(cl, Close); C(cl, Reset, a, NULL); C(cl, CopyBufferRegion, dst, 0, src, 0, 16); P_HR("close", C0(cl, Close)); P_HR("queue wait", C(queue, Wait, hold, 1)); l = (ID3D12CommandList *)cl; C(queue, ExecuteCommandLists, 1, &l); C(queue, Signal, fence, ++fence_at);
    P_NUM("not done", C0(fence, GetCompletedValue) < fence_at); P_HR("list reset in flight", C(cl, Reset, b, NULL)); P_HR("close in flight", C0(cl, Close));
    P_HR("allocator reset in flight", C0(a, Reset));
    C(dst, Map, 0, NULL, (void **)&m); P_NUM("not copied yet", m ? m[0] == 0 : -1); P_HR("release", C(hold, Signal, 1)); C(fence, SetEventOnCompletion, fence_at, fence_ev); P_NUM("done", WaitForSingleObject(fence_ev, 5000)); P_NUM("copied", m ? m[3] : -1); if (m) C(dst, Unmap, 0, NULL);
    P_HR("allocator reset after", C0(a, Reset)); C0(alloc, Reset); P_HR("list back", C(cl, Reset, alloc, NULL)); REL(hold); REL(a); REL(b); REL(src); REL(dst);
}
static void s_execute_many(void) { // nhiều danh sách một lần nộp, chạy lại danh sách cũ, nộp 0 danh sách
    enum { N = 6 }; ID3D12CommandAllocator *a[N] = { 0 }; ID3D12GraphicsCommandList *l[N] = { 0 }; ID3D12CommandList *p[N]; ID3D12Resource *src, *dst; UINT v[N], out[N + 1], i; if (!gpu_init()) return;
    for (i = 0; i < N; i++) v[i] = 100 + i; src = upload_new(v, sizeof v); dst = buf_new(D3D12_HEAP_TYPE_DEFAULT, sizeof out, D3D12_RESOURCE_FLAG_NONE); if (!src || !dst) return;
    for (i = 0; i < N; i++) { C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&a[i]); C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, a[i], NULL, &IID_ID3D12GraphicsCommandList, (void **)&l[i]); if (!l[i]) return;
        barrier_on(l[i], dst, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST); C(l[i], CopyBufferRegion, dst, i * 4, src, i * 4, 4); C(l[i], CopyBufferRegion, dst, N * 4, src, i * 4, 4); barrier_on(l[i], dst, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON); C0(l[i], Close); p[i] = (ID3D12CommandList *)l[i]; }
    C(queue, ExecuteCommandLists, 0, p); C(queue, ExecuteCommandLists, N, p); P_NUM("wait", queue_wait(queue)); buf_read(dst, D3D12_RESOURCE_STATE_COMMON, out, sizeof out); P_HEX("all copied", out, N * 4); P_NUM("last wins", out[N]);
    C(queue, ExecuteCommandLists, 1, p + 2); C(queue, ExecuteCommandLists, 1, p + 2); P_NUM("rerun wait", queue_wait(queue)); buf_read(dst, D3D12_RESOURCE_STATE_COMMON, out, sizeof out); P_NUM("rerun last", out[N]);
    P_HR("removed", C0(dev, GetDeviceRemovedReason)); for (i = 0; i < N; i++) { REL(l[i]); REL(a[i]); } REL(src); REL(dst);
}
static void s_bundle(void) {
    ID3D12CommandAllocator *a = NULL; ID3D12GraphicsCommandList *b = NULL; ID3D12Resource *u; D3D12_ROOT_PARAMETER p[2]; ID3D12RootSignature *rs; ID3D12PipelineState *ps; UINT out[4]; if (!gpu_init()) return;
    p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); p[1] = rp_const(0, 1); rs = root_new(p, 2, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); u = buf_new(D3D12_HEAP_TYPE_DEFAULT, 16, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); ps = cs_new(rs, "RWByteAddressBuffer b : register(u0); cbuffer c : register(b0) { uint k; }; [numthreads(1,1,1)] void main() { uint o; b.InterlockedAdd(0, k, o); }", "cs_5_0"); if (!rs || !u || !ps) return;
    C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_BUNDLE, &IID_ID3D12CommandAllocator, (void **)&a); P_HR("create", C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_BUNDLE, a, ps, &IID_ID3D12GraphicsCommandList, (void **)&b)); if (!b) return;
    C(b, SetComputeRootSignature, rs); C(b, SetComputeRoot32BitConstant, 1, 5, 0); C(b, Dispatch, 1, 1, 1); P_HR("close", C0(b, Close));
    C(cl, SetComputeRootSignature, rs); C(cl, SetPipelineState, ps); C(cl, SetComputeRootUnorderedAccessView, 0, C0(u, GetGPUVirtualAddress)); C(cl, ExecuteBundle, b); uav_barrier(u); C(cl, ExecuteBundle, b); uav_barrier(u);
    C(cl, Dispatch, 1, 1, 1); /* hằng 5 do bundle đặt vẫn còn hiệu lực */ buf_read(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, out, 16); P_NUM("bundle twice then inherited", out[0]);
    C(b, Reset, a, NULL); P_HR("empty close", C0(b, Close)); REL(b); REL(a); REL(u); REL(ps); REL(rs);
}
// Lệnh sai: runtime ghi nhận rồi báo ở Close. Mỗi loại một mục, để có sập cũng không mất mục khác.
static ID3D12GraphicsCommandList *open_type(D3D12_COMMAND_LIST_TYPE t, ID3D12CommandAllocator **a) { ID3D12GraphicsCommandList *l = NULL; *a = NULL; C(dev, CreateCommandAllocator, t, &IID_ID3D12CommandAllocator, (void **)a); if (*a) C(dev, CreateCommandList, 0, t, *a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&l); return l; }
static void bad_end(const char *n, ID3D12GraphicsCommandList *l, ID3D12CommandAllocator *a) { P_HR(n, C0(l, Close)); P_HR("close again", C0(l, Close)); P_HR("allocator reset", C0(a, Reset)); P_HR("reset", C(l, Reset, a, NULL)); P_HR("clean close", C0(l, Close)); P_HR("removed", C0(dev, GetDeviceRemovedReason)); C0(l, Release); C0(a, Release); }
static void s_err_bundle_copy(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; ID3D12Resource *s, *d; if (!gpu_init()) return; s = upload_new(NULL, 64); d = buf_new(D3D12_HEAP_TYPE_READBACK, 64, D3D12_RESOURCE_FLAG_NONE); l = open_type(D3D12_COMMAND_LIST_TYPE_BUNDLE, &a); if (!l) return; C(l, CopyBufferRegion, d, 0, s, 0, 16); bad_end("copy in bundle", l, a); REL(s); REL(d); }
static void s_err_compute_draw(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; if (!gpu_init()) return; l = open_type(D3D12_COMMAND_LIST_TYPE_COMPUTE, &a); if (!l) return; C(l, DrawInstanced, 3, 1, 0, 0); bad_end("draw in compute", l, a); }
static void s_err_copy_dispatch(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; if (!gpu_init()) return; l = open_type(D3D12_COMMAND_LIST_TYPE_COPY, &a); if (!l) return; C(l, Dispatch, 1, 1, 1); bad_end("dispatch in copy", l, a); }
static void s_err_viewports(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; D3D12_VIEWPORT v[17]; if (!gpu_init()) return; memset(v, 0, sizeof v); l = open_type(D3D12_COMMAND_LIST_TYPE_DIRECT, &a); if (!l) return; C(l, RSSetViewports, 17, v); bad_end("17 viewports", l, a); }
static void s_err_vb_slot(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; if (!gpu_init()) return; l = open_type(D3D12_COMMAND_LIST_TYPE_DIRECT, &a); if (!l) return; C(l, IASetVertexBuffers, 33, 1, NULL); bad_end("vertex buffer slot 33", l, a); }
static void s_err_copy_range(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; ID3D12Resource *s, *d; if (!gpu_init()) return; s = upload_new(NULL, 64); d = buf_new(D3D12_HEAP_TYPE_READBACK, 64, D3D12_RESOURCE_FLAG_NONE); l = open_type(D3D12_COMMAND_LIST_TYPE_DIRECT, &a); if (!l) return; C(l, CopyBufferRegion, d, 32, s, 0, 64); bad_end("copy past end", l, a); REL(s); REL(d); }
static void s_err_begin_query(void) { ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *l; D3D12_QUERY_HEAP_DESC q; ID3D12QueryHeap *h = NULL; if (!gpu_init()) return; memset(&q, 0, sizeof q); q.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION; q.Count = 2; C(dev, CreateQueryHeap, &q, &IID_ID3D12QueryHeap, (void **)&h); l = open_type(D3D12_COMMAND_LIST_TYPE_DIRECT, &a); if (!l || !h) return; C(l, BeginQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 0); bad_end("query left open", l, a); REL(h); }
PROBE_MAIN({ "queue", s_queue }, { "queue_time", s_queue_time }, { "allocator", s_allocator }, { "list_state", s_list_state }, { "list1", s_list1 }, { "list_interfaces", s_list_interfaces }, { "in_flight", s_in_flight }, { "execute_many", s_execute_many }, { "bundle", s_bundle },
    { "err_bundle_copy", s_err_bundle_copy }, { "err_compute_draw", s_err_compute_draw }, { "err_copy_dispatch", s_err_copy_dispatch }, { "err_viewports", s_err_viewports }, { "err_vb_slot", s_err_vb_slot }, { "err_copy_range", s_err_copy_range }, { "err_begin_query", s_err_begin_query })
