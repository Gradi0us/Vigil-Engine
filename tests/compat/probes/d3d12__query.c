// d3d12:  truy vấn và vị ngữ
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

#define RT D3D12_RESOURCE_STATE_RENDER_TARGET
static ID3D12QueryHeap *qh(int type, UINT n) { D3D12_QUERY_HEAP_DESC d; ID3D12QueryHeap *h = NULL; memset(&d, 0, sizeof d); d.Type = (D3D12_QUERY_HEAP_TYPE)type; d.Count = n; C(dev, CreateQueryHeap, &d, &IID_ID3D12QueryHeap, (void **)&h); return h; }
static ID3D12Resource *t_; static ID3D12DescriptorHeap *h_, *zh_; static ID3D12Resource *z_; static ID3D12RootSignature *rs_; static ID3D12PipelineState *ps_; static UINT64 r_[64];
static int init(void) { D3D12_RESOURCE_DESC d; ID3DBlob *v, *p; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; if (!gpu_init()) return 0; if (ps_) return 1; rs_ = root_new(NULL, 0, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 16, 16, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); t_ = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, RT, NULL); d = tex_desc(DXGI_FORMAT_D32_FLOAT, 16, 16, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); z_ = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, NULL); h_ = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, 0); zh_ = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, 0); if (!rs_ || !t_ || !z_ || !h_ || !zh_) return 0; C(dev, CreateRenderTargetView, t_, NULL, cpu_at(h_, 0)); C(dev, CreateDepthStencilView, z_, NULL, cpu_at(zh_, 0)); v = hlsl("float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0.5, 1); }", "main", "vs_5_0"); p = hlsl("float4 main() : SV_Target { return 1; }", "main", "ps_5_0"); if (!v || !p) return 0; gfx_desc(&g, rs_, v, p, DXGI_FORMAT_R8G8B8A8_UNORM); g.DSVFormat = DXGI_FORMAT_D32_FLOAT; g.DepthStencilState.DepthEnable = TRUE; g.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO; ps_ = gfx_new(&g); REL(v); REL(p); return ps_ != NULL; }
static void setup(float z) { float c[4] = { 0 }; D3D12_CPU_DESCRIPTOR_HANDLE a = cpu_at(h_, 0), b = cpu_at(zh_, 0); C(cl, ClearRenderTargetView, a, c, 0, NULL); C(cl, ClearDepthStencilView, b, D3D12_CLEAR_FLAG_DEPTH, z, 0, 0, NULL); C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, ps_); C(cl, OMSetRenderTargets, 1, &a, FALSE, &b); view_set(16, 16); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); }
static int resolve(ID3D12QueryHeap *h, int type, UINT first, UINT n, UINT bytes) { ID3D12Resource *b = buf_new(D3D12_HEAP_TYPE_READBACK, sizeof r_, 0); void *m = NULL; HRESULT hr; memset(r_, 0xEE, sizeof r_); if (!b) return 0; C(cl, ResolveQueryData, h, (D3D12_QUERY_TYPE)type, first, n, b, 0); hr = gpu_run(); C(b, Map, 0, NULL, &m); if (SUCCEEDED(hr) && m) memcpy(r_, m, bytes); else P_HR("resolve", hr); C0(b, Release); return SUCCEEDED(hr); }
static void s_heaps(void) { static const struct { const char *n; int t; UINT c, node; } t[] = { { "occlusion", 0, 8, 0 }, { "timestamp", 1, 8, 0 }, { "statistics", 2, 4, 0 }, { "stream out", 3, 4, 0 }, { "zero", 0, 0, 0 }, { "type 99", 99, 4, 0 }, { "node 2", 0, 4, 2 } }; int i; if (!gpu_init()) return; for (i = 0; i < COUNT(t); i++) { D3D12_QUERY_HEAP_DESC d; ID3D12QueryHeap *h = NULL; d.Type = (D3D12_QUERY_HEAP_TYPE)t[i].t; d.Count = t[i].c; d.NodeMask = t[i].node; P_HR(t[i].n, C(dev, CreateQueryHeap, &d, &IID_ID3D12QueryHeap, (void **)&h)); if (h) P_NUM(nm(t[i].n, "refs"), refs(h)); REL(h); } }
static void s_occlusion(void) { ID3D12QueryHeap *h; D3D12_RECT r; if (!init()) return; h = qh(0, 8); if (!h) return; r.left = r.top = 0; r.right = 5; r.bottom = 4; setup(1); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 0); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 0); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 1); C(cl, EndQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 1); C(cl, RSSetScissorRects, 1, &r); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 2); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 2); setup(0.25f); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 3); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 3); resolve(h, 0, 0, 4, 32); P_NUM("full", r_[0]); P_NUM("empty", r_[1]); P_NUM("scissored twice", r_[2]); P_NUM("hidden", r_[3]); setup(1); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 5); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 5); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 6); C(cl, EndQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 6); resolve(h, 1, 5, 2, 16); P_NUM("binary visible", r_[0]); P_NUM("binary none", r_[1]); REL(h); }
static void s_timestamp(void) { ID3D12QueryHeap *h; UINT64 f = 0; if (!init()) return; h = qh(1, 8); if (!h) return; C(cl, EndQuery, h, D3D12_QUERY_TYPE_TIMESTAMP, 0); setup(1); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_TIMESTAMP, 1); resolve(h, 2, 0, 2, 16); C(queue, GetTimestampFrequency, &f); P_NUM("ordered", r_[1] >= r_[0]); P_NUM("nonzero", r_[0] != 0); P_NUM("under a second", f && r_[1] - r_[0] < f); { UINT64 g = 0, c = 0; C(queue, GetClockCalibration, &g, &c); P_NUM("calibration same clock", f && g >= r_[1] && g - r_[1] < f * 5); } REL(h); }
static void s_statistics(void) { static const char *const n[] = { "IAVertices", "IAPrimitives", "VSInvocations", "GSInvocations", "GSPrimitives", "CInvocations", "CPrimitives", "PSInvocations", "HSInvocations", "DSInvocations", "CSInvocations" }; ID3D12QueryHeap *h; int i; if (!init()) return; h = qh(2, 2); if (!h) { P_SKIP("statistics"); return; } setup(1); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0); C(cl, DrawInstanced, 6, 2, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0); resolve(h, 3, 0, 1, 88); for (i = 0; i < 11; i++) if (i == 2 || i == 6 || i == 7) P_NUM(nm(n[i], "> 0"), r_[i] > 0); else P_NUM(n[i], r_[i]); REL(h); }
static void s_reuse(void) { ID3D12QueryHeap *h; int i, bad = 0; if (!init()) return; h = qh(0, 1); if (!h) return; for (i = 0; i < 5; i++) { D3D12_RECT r; setup(1); r.left = r.top = 0; r.right = i; r.bottom = 1; C(cl, RSSetScissorRects, 1, &r); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 0); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_OCCLUSION, 0); resolve(h, 0, 0, 1, 8); bad += r_[0] != (UINT64)i; } P_NUM("wrong counts", bad); REL(h); }
static void s_predication(void) { // vị ngữ bỏ qua lệnh vẽ, xoá và chép
    UINT64 v[4] = { 0, 1, 0x100000000ull, 0 }; ID3D12Resource *b; UINT px[256]; int i; static const struct { const char *n; int at, op; } t[] = { { "0 equal zero", 0, 0 }, { "0 not equal zero", 0, 1 }, { "1 equal zero", 1, 0 }, { "1 not equal zero", 1, 1 }, { "high word equal zero", 2, 0 } }; if (!init()) return; b = buf_new(D3D12_HEAP_TYPE_DEFAULT, 32, 0); { ID3D12Resource *u = upload_new(v, 32); if (!b || !u) return; C(cl, CopyBufferRegion, b, 0, u, 0, 32); gpu_run(); C0(u, Release); }
    for (i = 0; i < COUNT(t); i++) { setup(1); barrier(b, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PREDICATION); C(cl, SetPredication, b, t[i].at * 8, (D3D12_PREDICATION_OP)t[i].op); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, SetPredication, NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); tex_read(t_, 0, RT, px, sizeof px); P_NUM(nm(t[i].n, "drawn"), px[40] != 0); }
    { float c[4] = { 1, 0, 0, 1 }; setup(1); barrier(b, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PREDICATION); C(cl, SetPredication, b, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); C(cl, ClearRenderTargetView, cpu_at(h_, 0), c, 0, NULL); C(cl, SetPredication, NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); tex_read(t_, 0, RT, px, sizeof px); P_HR("clear predicated", px[40]); } REL(b);
}
static void s_from_occlusion(void) { // câu hỏi che khuất lái thẳng vị ngữ, không qua CPU
    ID3D12QueryHeap *h; ID3D12Resource *b; UINT px[256]; if (!init()) return; h = qh(0, 2); b = buf_new(D3D12_HEAP_TYPE_DEFAULT, 16, 0); if (!h || !b) return; setup(1); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 0); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, EndQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 0); C(cl, BeginQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 1); C(cl, EndQuery, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 1); C(cl, ResolveQueryData, h, D3D12_QUERY_TYPE_BINARY_OCCLUSION, 0, 2, b, 0); barrier(b, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PREDICATION); setup(1); C(cl, SetPredication, b, 8, D3D12_PREDICATION_OP_EQUAL_ZERO); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, SetPredication, NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); tex_read(t_, 0, RT, px, sizeof px); P_NUM("nothing seen skips draw", px[40]); setup(1); barrier(b, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PREDICATION); C(cl, SetPredication, b, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, SetPredication, NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); tex_read(t_, 0, RT, px, sizeof px); P_HR("seen draws", px[40]); REL(h); REL(b);
}
PROBE_MAIN({ "heaps", s_heaps }, { "occlusion", s_occlusion }, { "timestamp", s_timestamp }, { "statistics", s_statistics }, { "reuse", s_reuse }, { "predication", s_predication }, { "from_occlusion", s_from_occlusion })
