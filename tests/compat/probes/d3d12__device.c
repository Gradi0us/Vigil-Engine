// d3d12:  tạo thiết bị, giao diện, dữ liệu riêng, đếm lượt giữ, CheckFeatureSupport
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

static void s_create(void) {
    ID3D12Device *a = NULL, *b = NULL; void *o; HRESULT hr;
    static const struct { const char *n; UINT l; } bad[] = { { "level 0", 0 }, { "level 9_1", 0x9100 }, { "level 9_3", 0x9300 }, { "level 10_0", 0xa000 }, { "level 10_1", 0xa100 }, { "level 11_2", 0xb200 }, { "level ffff", 0xffff } };
    int i;
    if (!(a = device_open())) { P_SKIP("device"); return; }
    P_NUM("refs first", refs(a));
    P_HR("test only 11_0", D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, NULL));
    P_HR("test only 11_1", D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_1, &IID_ID3D12Device, NULL));
    P_HR("test only 12_0", D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_12_0, &IID_ID3D12Device, NULL));
    for (i = 0; i < COUNT(bad); i++) { o = (void *)(size_t)1; P_HR(bad[i].n, D3D12CreateDevice(NULL, (D3D_FEATURE_LEVEL)bad[i].l, &IID_ID3D12Device, &o)); P_NUM(nm(bad[i].n, "out null"), o == NULL); }
    o = NULL; P_HR("bad iid", D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Fence, &o)); P_NUM("bad iid out null", o == NULL);
    b = NULL; hr = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_1, &IID_ID3D12Device, (void **)&b); P_HR("second", hr);
    P_NUM("same pointer", a == b); if (b) { P_NUM("refs second", refs(b)); P_NUM("release second", C0(b, Release)); }
    o = NULL; hr = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_IUnknown, &o); P_HR("as IUnknown", hr); if (o) C0((IUnknown *)o, Release);
    o = NULL; hr = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Object, &o); P_HR("as Object", hr); if (o) C0((IUnknown *)o, Release);
    P_NUM("release last", C0(a, Release));
    a = device_open(); P_NUM("create again", a != NULL); if (a) { P_NUM("refs again", refs(a)); C0(a, Release); }
}
static void s_exports(void) {
    static const char *const n[] = { "D3D12CreateDevice", "D3D12GetDebugInterface", "D3D12SerializeRootSignature", "D3D12SerializeVersionedRootSignature", "D3D12CreateRootSignatureDeserializer", "D3D12CreateVersionedRootSignatureDeserializer", "D3D12EnableExperimentalFeatures", "D3D12GetInterface", "D3D12NoSuchFunction" };
    HMODULE m = LoadLibraryW(L"d3d12.dll"); int i;
    P_NUM("module", m != NULL); if (!m) return;
    for (i = 0; i < COUNT(n); i++) P_NUM(n[i], GetProcAddress(m, n[i]) != NULL);
}
static const struct { const char *n; GUID g; } device_ids[] = {
    { "IUnknown", { 0x00000000, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } } }, { "ID3D12Object", { 0xc4fec28f, 0x7966, 0x4e95, { 0x9f, 0x94, 0xf4, 0x31, 0xcb, 0x56, 0xc3, 0xb8 } } },
    { "ID3D12DeviceChild", { 0x905db94b, 0xa00c, 0x4140, { 0x9d, 0xf5, 0x2b, 0x64, 0xca, 0x9e, 0xa3, 0x57 } } }, { "ID3D12Pageable", { 0x63ee58fb, 0x1268, 0x4835, { 0x86, 0xda, 0xf0, 0x08, 0xce, 0x62, 0xf0, 0xd6 } } },
    { "ID3D12Device", { 0x189819f1, 0x1db6, 0x4b57, { 0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7 } } }, { "ID3D12Device1", { 0x77acce80, 0x638e, 0x4e65, { 0x88, 0x95, 0xc1, 0xf2, 0x33, 0x86, 0x86, 0x3e } } },
    { "ID3D12Device2", { 0x30baa41e, 0xb15b, 0x475c, { 0xa0, 0xbb, 0x1a, 0xf5, 0xc5, 0xb6, 0x43, 0x28 } } }, { "ID3D12Device3", { 0x81dadc15, 0x2bad, 0x4392, { 0x93, 0xc5, 0x10, 0x13, 0x45, 0xc4, 0xaa, 0x98 } } },
    { "ID3D12Device4", { 0xe865df17, 0xa9ee, 0x46f9, { 0xa4, 0x63, 0x30, 0x98, 0x31, 0x5a, 0xa2, 0xe5 } } }, { "ID3D12Device5", { 0x8b4f173b, 0x2fea, 0x4b80, { 0x8f, 0x58, 0x43, 0x07, 0x19, 0x1a, 0xb9, 0x5d } } },
    { "ID3D12Device6", { 0xc70b221b, 0x40e4, 0x4a17, { 0x89, 0xaf, 0x02, 0x5a, 0x07, 0x27, 0xa6, 0xdc } } }, { "ID3D12Device7", { 0x5c014b53, 0x68a1, 0x4b9b, { 0x8b, 0xd1, 0xdd, 0x60, 0x46, 0xb9, 0x35, 0x8b } } },
    { "ID3D12Device8", { 0x9218e6bb, 0xf944, 0x4f7e, { 0xa7, 0x5c, 0xb1, 0xb2, 0xc7, 0xb7, 0x01, 0xf3 } } }, { "ID3D12Device9", { 0x4c80e962, 0xf032, 0x4f60, { 0xbc, 0x9e, 0xeb, 0xc2, 0xcf, 0xa1, 0xd8, 0x3c } } },
    { "ID3D12Device10", { 0x517f8718, 0xaa66, 0x49f9, { 0xb0, 0x2b, 0xa7, 0xab, 0x89, 0xc0, 0x60, 0x31 } } }, { "ID3D12InfoQueue", { 0x0742a90b, 0xc387, 0x483f, { 0xb9, 0x46, 0x30, 0xa7, 0xe4, 0xe6, 0x14, 0x58 } } },
    { "ID3D12DeviceRemovedExtendedData", { 0x98931d33, 0x5ae8, 0x4791, { 0xaa, 0x3c, 0x1a, 0x73, 0xa2, 0x93, 0x4e, 0x71 } } }, { "IDXGIDevice", { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } } },
    { "ID3D11Device", { 0xdb6f6ddb, 0xac77, 0x4e88, { 0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40 } } } };
static void s_interfaces(void) {
    int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(device_ids); i++) { void *o = (void *)(size_t)1; HRESULT hr = C(dev, QueryInterface, &device_ids[i].g, &o); P_HR(device_ids[i].n, hr); if (SUCCEEDED(hr) && o) C0((IUnknown *)o, Release); else P_NUM(nm(device_ids[i].n, "null"), o == NULL); }
}
static void s_child_interfaces(void) { // mỗi loại đối tượng con nhận giao diện gốc nào
    static const int base[] = { 0, 1, 2, 3, 4 }; void *obj[10]; const char *name[10]; int n = 0, i, k; D3D12_QUERY_HEAP_DESC qd; D3D12_HEAP_DESC hd; ID3D12RootSignature *rs; ID3D12QueryHeap *qh = NULL; ID3D12Heap *hp = NULL; ID3D12DescriptorHeap *dh;
    if (!gpu_init()) return;
    memset(&qd, 0, sizeof qd); qd.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION; qd.Count = 4; C(dev, CreateQueryHeap, &qd, &IID_ID3D12QueryHeap, (void **)&qh);
    memset(&hd, 0, sizeof hd); hd.SizeInBytes = 65536; hd.Properties = heap_props(D3D12_HEAP_TYPE_DEFAULT); hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS; C(dev, CreateHeap, &hd, &IID_ID3D12Heap, (void **)&hp);
    rs = root_new(NULL, 0, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); dh = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, 0);
#define ADD(a, b) name[n] = a; obj[n++] = (void *)(b)
    ADD("queue", queue); ADD("allocator", alloc); ADD("list", cl); ADD("fence", fence); ADD("rootsig", rs); ADD("descheap", dh); ADD("queryheap", qh); ADD("heap", hp);
    for (i = 0; i < n; i++) { ID3D12DeviceChild *c = (ID3D12DeviceChild *)obj[i]; ID3D12Device *d = NULL; if (!c) { P_SKIP(name[i]); continue; }
        for (k = 0; k < COUNT(base); k++) { void *o = NULL; HRESULT hr = C(c, QueryInterface, &device_ids[base[k]].g, &o); P_HR(nm(name[i], device_ids[base[k]].n), hr); if (o) C0((IUnknown *)o, Release); }
        P_HR(nm(name[i], "GetDevice"), C(c, GetDevice, &IID_ID3D12Device, (void **)&d)); P_NUM(nm(name[i], "same device"), d == dev); REL(d); }
    REL(rs); REL(dh); REL(qh); REL(hp);
}
static void s_basics(void) {
    LUID id; IDXGIFactory4 *f = NULL; IDXGIAdapter *a = NULL; UINT inc[4]; int i;
    if (!gpu_init()) return;
    P_NUM("node count", C0(dev, GetNodeCount)); P_HR("removed reason", C0(dev, GetDeviceRemovedReason));
    for (i = 0; i < 4; i++) { inc[i] = C(dev, GetDescriptorHandleIncrementSize, (D3D12_DESCRIPTOR_HEAP_TYPE)i); P_NUM(nmi("increment positive", i), inc[i] > 0); }
    memset(&id, 0, sizeof id); ((void *(STDMETHODCALLTYPE *)(ID3D12Device *, LUID *))dev->lpVtbl->GetAdapterLuid)(dev, &id); P_NUM("luid set", id.LowPart != 0 || id.HighPart != 0);
    P_HR("factory", CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&f)); if (f) { P_HR("adapter by luid", C(f, EnumAdapterByLuid, id, &IID_IDXGIAdapter, (void **)&a)); if (a) { DXGI_ADAPTER_DESC d; memset(&d, 0, sizeof d); C(a, GetDesc, &d); P_NUM("luid match", !memcmp(&d.AdapterLuid, &id, sizeof id)); P_HR("create on adapter", D3D12CreateDevice((IUnknown *)a, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, NULL)); C0(a, Release); } C0(f, Release); }
    P_HR("experimental none", D3D12EnableExperimentalFeatures(0, NULL, NULL, NULL));
}
static void s_custom_heap(void) {
    static const char *const n[] = { "default", "upload", "readback" }; int i; if (!gpu_init()) return;
    for (i = 0; i < 3; i++) { D3D12_HEAP_PROPERTIES p; memset(&p, 0, sizeof p); ((void *(STDMETHODCALLTYPE *)(ID3D12Device *, D3D12_HEAP_PROPERTIES *, UINT, D3D12_HEAP_TYPE))dev->lpVtbl->GetCustomHeapProperties)(dev, &p, 0, (D3D12_HEAP_TYPE)(i + 1));
        P_NUM(nm(n[i], "type"), p.Type); P_NUM(nm(n[i], "cpu visible"), p.CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE || p.CPUPageProperty == D3D12_CPU_PAGE_PROPERTY_WRITE_BACK); P_NUM(nm(n[i], "node masks"), p.CreationNodeMask * 10 + p.VisibleNodeMask); }
}
static void s_dred(void) { // Unreal Engine bật DRED ngay trước khi tạo thiết bị
    static const GUID set = { 0x82bc481c, 0x6b9b, 0x4030, { 0xae, 0xdb, 0x7e, 0xe3, 0xd1, 0xdf, 0x1e, 0x63 } }, set1 = { 0xdbd5ae51, 0x3317, 0x4f0a, { 0xad, 0xf9, 0x1d, 0x7c, 0xed, 0xca, 0xae, 0x0b } }; IUnknown *o = NULL;
    HRESULT hr = D3D12GetDebugInterface(&set, (void **)&o); P_HR("DRED settings", hr); REL(o); hr = D3D12GetDebugInterface(&set1, (void **)&o); P_HR("DRED settings 1", hr); REL(o);
    o = (IUnknown *)(size_t)1; hr = D3D12GetDebugInterface(&IID_ID3D12Device, (void **)&o); P_NUM("debug wrong iid fails", FAILED(hr));
}
static void s_private(void) {
    static const GUID k1 = { 0x11223344, 1, 2, { 1, 2, 3, 4, 5, 6, 7, 8 } }, k2 = { 0x55667788, 1, 2, { 1, 2, 3, 4, 5, 6, 7, 8 } }; static const GUID name = { 0x4cca5fd8, 0x921f, 0x42c8, { 0x85, 0x66, 0x70, 0xca, 0xf2, 0xa9, 0xb7, 0x41 } };
    char b[64]; UINT n; ID3D12Fence *f = NULL; IUnknown *u; ULONG before;
    if (!gpu_init()) return;
    n = 64; P_HR("get missing", C(queue, GetPrivateData, &k1, &n, b)); P_NUM("get missing size", n);
    P_HR("set", C(queue, SetPrivateData, &k1, 6, "hello")); n = 64; memset(b, 0, 64); P_HR("get", C(queue, GetPrivateData, &k1, &n, b)); P_NUM("get size", n); P_STR("get data", b);
    n = 0; P_HR("get size only", C(queue, GetPrivateData, &k1, &n, NULL)); P_NUM("size only", n);
    n = 3; P_HR("get small", C(queue, GetPrivateData, &k1, &n, b)); P_NUM("small size", n);
    P_HR("replace", C(queue, SetPrivateData, &k1, 3, "ab")); n = 64; P_HR("get replaced", C(queue, GetPrivateData, &k1, &n, b)); P_NUM("replaced size", n);
    P_HR("other object", C(alloc, GetPrivateData, &k1, &n, b));
    P_HR("delete", C(queue, SetPrivateData, &k1, 0, NULL)); P_HR("delete again", C(queue, SetPrivateData, &k1, 0, NULL)); n = 64; P_HR("get deleted", C(queue, GetPrivateData, &k1, &n, b));
    C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f); if (f) { before = refs(f);
        P_HR("set interface", C(queue, SetPrivateDataInterface, &k2, (IUnknown *)f)); P_NUM("interface ref added", refs(f) - before);
        u = NULL; n = sizeof u; P_HR("get interface", C(queue, GetPrivateData, &k2, &n, &u)); P_NUM("interface same", (void *)u == (void *)f); P_NUM("interface size", n == sizeof(void *)); P_NUM("get adds ref", refs(f) - before); if (u) C0(u, Release);
        P_HR("clear interface", C(queue, SetPrivateDataInterface, &k2, NULL)); P_NUM("interface ref dropped", refs(f) - before); C0(f, Release); }
    P_HR("set name", C(queue, SetName, L"Main")); n = 0; P_HR("name size", C(queue, GetPrivateData, &name, &n, NULL)); P_NUM("name bytes", n); n = 64; memset(b, 0, 64); P_HR("name get", C(queue, GetPrivateData, &name, &n, b)); P_WSTR("name", (const wchar_t *)b);
    P_HR("name device", C(dev, SetName, L"Dev")); P_HR("name list", C(cl, SetName, L"List")); P_HR("name empty", C(queue, SetName, L"")); n = 0; P_HR("empty size", C(queue, GetPrivateData, &name, &n, NULL)); P_NUM("empty bytes", n);
}
static void s_refs(void) { // số lượt giữ thiết bị khi tạo và bỏ đối tượng con
    ULONG base; ID3D12Fence *f = NULL; ID3D12Resource *r; ID3D12DescriptorHeap *h; ID3D12RootSignature *s; if (!gpu_init()) return; base = refs(dev);
    C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f); P_NUM("fence holds", refs(dev) - base); P_NUM("fence refs", refs(f)); REL(f); P_NUM("after fence", refs(dev) - base);
    r = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_NONE); P_NUM("buffer holds", refs(dev) - base); P_NUM("buffer refs", refs(r)); REL(r); P_NUM("after buffer", refs(dev) - base);
    h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, 1); P_NUM("descheap holds", refs(dev) - base); REL(h); P_NUM("after descheap", refs(dev) - base);
    s = root_new(NULL, 0, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); P_NUM("rootsig holds", refs(dev) - base); REL(s); P_NUM("after rootsig", refs(dev) - base);
}
#define F(id, st) { #id, (UINT)D3D12_FEATURE_##id, sizeof(st) }
static void s_feature_sizes(void) { // chỉ hỏi mã trả về, không in khả năng của máy
    static const struct { const char *n; UINT id, size; } t[] = { F(D3D12_OPTIONS, D3D12_FEATURE_DATA_D3D12_OPTIONS), F(ARCHITECTURE, D3D12_FEATURE_DATA_ARCHITECTURE), F(GPU_VIRTUAL_ADDRESS_SUPPORT, D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT), F(D3D12_OPTIONS1, D3D12_FEATURE_DATA_D3D12_OPTIONS1), F(PROTECTED_RESOURCE_SESSION_SUPPORT, D3D12_FEATURE_DATA_PROTECTED_RESOURCE_SESSION_SUPPORT), F(ARCHITECTURE1, D3D12_FEATURE_DATA_ARCHITECTURE1),
        F(D3D12_OPTIONS2, D3D12_FEATURE_DATA_D3D12_OPTIONS2), F(SHADER_CACHE, D3D12_FEATURE_DATA_SHADER_CACHE), F(COMMAND_QUEUE_PRIORITY, D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY), F(D3D12_OPTIONS3, D3D12_FEATURE_DATA_D3D12_OPTIONS3), F(EXISTING_HEAPS, D3D12_FEATURE_DATA_EXISTING_HEAPS), F(D3D12_OPTIONS4, D3D12_FEATURE_DATA_D3D12_OPTIONS4), F(SERIALIZATION, D3D12_FEATURE_DATA_SERIALIZATION), F(CROSS_NODE, D3D12_FEATURE_DATA_CROSS_NODE), F(D3D12_OPTIONS5, D3D12_FEATURE_DATA_D3D12_OPTIONS5),
        { "OPTIONS6", 30, 20 }, { "OPTIONS7", 32, 8 }, { "OPTIONS8", 36, 4 }, { "OPTIONS9", 37, 24 }, { "OPTIONS10", 39, 8 }, { "OPTIONS11", 40, 4 }, { "OPTIONS12", 41, 12 }, { "OPTIONS13", 42, 24 } };
    UINT64 b[32]; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { memset(b, 0, sizeof b); P_HR(t[i].n, C(dev, CheckFeatureSupport, (D3D12_FEATURE)t[i].id, b, t[i].size)); memset(b, 0, sizeof b); P_HR(nm(t[i].n, "too big"), C(dev, CheckFeatureSupport, (D3D12_FEATURE)t[i].id, b, t[i].size + 4)); }
    P_HR("size 0", C(dev, CheckFeatureSupport, D3D12_FEATURE_D3D12_OPTIONS, b, 0)); P_HR("unknown id", C(dev, CheckFeatureSupport, (D3D12_FEATURE)9999, b, 4)); P_HR("gap id", C(dev, CheckFeatureSupport, (D3D12_FEATURE)11, b, 4));
}
static void s_feature_levels(void) {
    static const struct { const char *n; UINT c; UINT l[4]; } t[] = { { "11_0", 1, { 0xb000 } }, { "11_0 11_1", 2, { 0xb000, 0xb100 } }, { "reversed", 3, { 0xb100, 0xb000, 0xa000 } }, { "9_1 only", 1, { 0x9100 } }, { "10_1 only", 1, { 0xa100 } }, { "unknown first", 2, { 0x1234, 0xb000 } }, { "above all", 2, { 0xff00, 0xb000 } } };
    D3D12_FEATURE_DATA_FEATURE_LEVELS d; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { memset(&d, 0, sizeof d); d.NumFeatureLevels = t[i].c; d.pFeatureLevelsRequested = (const D3D_FEATURE_LEVEL *)t[i].l; P_HR(t[i].n, C(dev, CheckFeatureSupport, D3D12_FEATURE_FEATURE_LEVELS, &d, sizeof d)); P_NUM(nm(t[i].n, "max"), d.MaxSupportedFeatureLevel); }
    memset(&d, 0, sizeof d); d.pFeatureLevelsRequested = (const D3D_FEATURE_LEVEL *)t[0].l; P_HR("none", C(dev, CheckFeatureSupport, D3D12_FEATURE_FEATURE_LEVELS, &d, sizeof d));
}
static void s_feature_versions(void) {
    static const UINT sm[] = { 0, 0x50, 0x51, 0x60, 0x61, 0x99 }, rs[] = { 0, 1, 2, 0x99 }; int i; char n[32]; if (!gpu_init()) return;
    for (i = 0; i < COUNT(sm); i++) { D3D12_FEATURE_DATA_SHADER_MODEL d; d.HighestShaderModel = (D3D_SHADER_MODEL)sm[i]; sprintf(n, "shader model %x", sm[i]); P_HR(n, C(dev, CheckFeatureSupport, D3D12_FEATURE_SHADER_MODEL, &d, sizeof d)); P_NUM(nm(n, "value"), d.HighestShaderModel); }
    for (i = 0; i < COUNT(rs); i++) { D3D12_FEATURE_DATA_ROOT_SIGNATURE d; d.HighestVersion = (D3D_ROOT_SIGNATURE_VERSION)rs[i]; sprintf(n, "root version %x", rs[i]); P_HR(n, C(dev, CheckFeatureSupport, D3D12_FEATURE_ROOT_SIGNATURE, &d, sizeof d)); P_NUM(nm(n, "value"), d.HighestVersion); }
}
static void s_feature_formats(void) {
    static const struct { const char *n; UINT f; } t[] = { { "UNKNOWN", 0 }, { "RGBA32F", 2 }, { "RGBA16F", 10 }, { "R32G8X24_TYPELESS", 19 }, { "D32_S8", 20 }, { "R32_X8X24", 21 }, { "RGB10A2", 24 }, { "R11G11B10F", 26 }, { "RGBA8", 28 }, { "RGBA8_SRGB", 29 }, { "D32", 40 }, { "R32F", 41 }, { "R32U", 42 }, { "R24G8_TYPELESS", 44 }, { "D24_S8", 45 }, { "D16", 55 }, { "R8", 61 }, { "R9G9B9E5", 67 }, { "BC1", 71 }, { "BC3", 77 }, { "BC5", 83 }, { "BGRA8", 87 }, { "BC6H", 95 }, { "BC7", 98 }, { "NV12", 103 }, { "P010", 104 }, { "bad 200", 200 } };
    int i; if (!gpu_init()) return; // các bit mà mọi thiết bị mức 11_0 phải có, theo bảng định dạng của Direct3D
    for (i = 0; i < COUNT(t); i++) { D3D12_FEATURE_DATA_FORMAT_INFO d; memset(&d, 0, sizeof d); d.Format = (DXGI_FORMAT)t[i].f; P_HR(nm(t[i].n, "info"), C(dev, CheckFeatureSupport, D3D12_FEATURE_FORMAT_INFO, &d, sizeof d)); P_NUM(nm(t[i].n, "planes"), d.PlaneCount); }
    for (i = 1; i < COUNT(t); i++) { D3D12_FEATURE_DATA_FORMAT_SUPPORT d; UINT m = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_MIP | D3D12_FORMAT_SUPPORT1_SHADER_LOAD | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE; HRESULT hr; if (t[i].f == 103 || t[i].f == 104) continue; /* phim: tuỳ máy */
        memset(&d, 0, sizeof d); d.Format = (DXGI_FORMAT)t[i].f; hr = C(dev, CheckFeatureSupport, D3D12_FEATURE_FORMAT_SUPPORT, &d, sizeof d); P_HR(nm(t[i].n, "support"), hr); P_NUM(nm(t[i].n, "texture bits"), d.Support1 & m);
        P_NUM(nm(t[i].n, "depth"), (d.Support1 & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL) != 0); if (t[i].f == 28 || t[i].f == 29 || t[i].f == 10 || t[i].f == 24 || t[i].f == 26 || t[i].f == 87 || t[i].f == 41) P_NUM(nm(t[i].n, "target blend resolve"), d.Support1 & (D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_BLENDABLE | D3D12_FORMAT_SUPPORT1_MULTISAMPLE_RENDERTARGET)); }
    { D3D12_FEATURE_DATA_FORMAT_SUPPORT d; memset(&d, 0, sizeof d); d.Format = DXGI_FORMAT_R32_UINT; C(dev, CheckFeatureSupport, D3D12_FEATURE_FORMAT_SUPPORT, &d, sizeof d); P_NUM("R32U atomics", d.Support2 & 0x3f); P_NUM("R32U typed load store", d.Support2 & (D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE)); P_NUM("R32U index", (d.Support1 & D3D12_FORMAT_SUPPORT1_IA_INDEX_BUFFER) != 0); }
}
static void s_feature_msaa(void) {
    static const struct { const char *n; UINT f, c; } t[] = { { "rgba8 x1", 28, 1 }, { "rgba8 x4", 28, 4 }, { "rgba8 x0", 28, 0 }, { "rgba8 x3", 28, 3 }, { "rgba8 x64", 28, 64 }, { "d32 x1", 40, 1 }, { "d32 x4", 40, 4 }, { "d24s8 x4", 45, 4 }, { "bc1 x4", 71, 4 }, { "unknown x1", 0, 1 }, { "unknown x4", 0, 4 }, { "bad x4", 200, 4 } }; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS d; memset(&d, 0, sizeof d); d.Format = (DXGI_FORMAT)t[i].f; d.SampleCount = t[i].c; P_HR(t[i].n, C(dev, CheckFeatureSupport, D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &d, sizeof d)); P_NUM(nm(t[i].n, "levels > 0"), d.NumQualityLevels > 0); }
}
static void s_feature_nodes(void) {
    D3D12_FEATURE_DATA_ARCHITECTURE a; D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY p; D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT v; if (!gpu_init()) return;
    memset(&a, 0, sizeof a); a.NodeIndex = 1; P_HR("architecture node 1", C(dev, CheckFeatureSupport, D3D12_FEATURE_ARCHITECTURE, &a, sizeof a));
    memset(&p, 0, sizeof p); p.CommandListType = D3D12_COMMAND_LIST_TYPE_DIRECT; p.Priority = 0; P_HR("priority normal", C(dev, CheckFeatureSupport, D3D12_FEATURE_COMMAND_QUEUE_PRIORITY, &p, sizeof p)); P_NUM("priority normal ok", p.PriorityForTypeIsSupported);
    p.Priority = 100; p.PriorityForTypeIsSupported = 0; P_HR("priority high", C(dev, CheckFeatureSupport, D3D12_FEATURE_COMMAND_QUEUE_PRIORITY, &p, sizeof p)); P_NUM("priority high ok", p.PriorityForTypeIsSupported);
    p.Priority = 7; P_HR("priority odd", C(dev, CheckFeatureSupport, D3D12_FEATURE_COMMAND_QUEUE_PRIORITY, &p, sizeof p)); p.Priority = 0; p.CommandListType = (D3D12_COMMAND_LIST_TYPE)99; P_HR("priority bad type", C(dev, CheckFeatureSupport, D3D12_FEATURE_COMMAND_QUEUE_PRIORITY, &p, sizeof p));
    memset(&v, 0, sizeof v); C(dev, CheckFeatureSupport, D3D12_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT, &v, sizeof v); P_NUM("va bits per resource >= 32", v.MaxGPUVirtualAddressBitsPerResource >= 32);
}
static void s_meta(void) { // không có meta command: trò hỏi trước rồi mới dùng
    ID3D12Device5 *d5 = NULL; UINT n = 77; HRESULT hr; if (!gpu_init()) return; if (FAILED(C(dev, QueryInterface, &IID_ID3D12Device5, (void **)&d5))) { P_SKIP("device5"); return; }
    hr = C(d5, EnumerateMetaCommands, &n, NULL); P_HR("enumerate", hr); C0(d5, Release);
}
PROBE_MAIN({ "create", s_create }, { "exports", s_exports }, { "interfaces", s_interfaces }, { "child_interfaces", s_child_interfaces }, { "basics", s_basics }, { "custom_heap", s_custom_heap }, { "dred", s_dred }, { "private_data", s_private }, { "refs", s_refs }, { "feature_sizes", s_feature_sizes }, { "feature_levels", s_feature_levels }, { "feature_versions", s_feature_versions }, { "feature_formats", s_feature_formats }, { "feature_msaa", s_feature_msaa }, { "feature_nodes", s_feature_nodes }, { "meta_commands", s_meta })
