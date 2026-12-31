// d3d12:  tạo tài nguyên, heap, đặt chỗ, Map, cỡ cấp phát, cư trú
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

static ID3D12Resource *last_; // tài nguyên vừa tạo được
static void try_res(const char *n, D3D12_HEAP_TYPE t, const D3D12_RESOURCE_DESC *d, D3D12_RESOURCE_STATES s, const D3D12_CLEAR_VALUE *v) { D3D12_HEAP_PROPERTIES p = heap_props(t); HRESULT hr; REL(last_); hr = C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, d, s, v, &IID_ID3D12Resource, (void **)&last_); P_HR(n, hr); }
#define TRY(n, t, d, s, v) try_res(n, D3D12_HEAP_TYPE_##t, d, s, v)
#define COMMON D3D12_RESOURCE_STATE_COMMON
static void s_buffer(void) {
    D3D12_RESOURCE_DESC d; if (!gpu_init()) return;
    d = buf_desc(256, 0); TRY("ok", DEFAULT, &d, COMMON, NULL); d = buf_desc(1, 0); TRY("one byte", DEFAULT, &d, COMMON, NULL); if (last_) { res_desc(last_, &d); P_NUM("one byte width", d.Width); P_NUM("alignment", d.Alignment); P_NUM("mips", d.MipLevels); P_NUM("layout", d.Layout); }
    d = buf_desc(0, 0); TRY("size 0", DEFAULT, &d, COMMON, NULL); P_NUM("size 0 null", last_ == NULL); d = buf_desc(256, 0); d.Height = 2; TRY("height 2", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, 0); d.Height = 0; TRY("height 0", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, 0); d.DepthOrArraySize = 2; TRY("depth 2", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, 0); d.MipLevels = 0; TRY("mips 0", DEFAULT, &d, COMMON, NULL);
    d = buf_desc(256, 0); d.Format = DXGI_FORMAT_R8_UNORM; TRY("format", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, 0); d.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN; TRY("layout unknown", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, 0); d.SampleDesc.Count = 0; TRY("samples 0", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, 0); d.SampleDesc.Quality = 1; TRY("quality 1", DEFAULT, &d, COMMON, NULL);
    d = buf_desc(256, 0); d.Alignment = 65536; TRY("align 64K", DEFAULT, &d, COMMON, NULL); d.Alignment = 4096; TRY("align 4K", DEFAULT, &d, COMMON, NULL); d.Alignment = 4194304; TRY("align 4M", DEFAULT, &d, COMMON, NULL); d.Alignment = 100; TRY("align 100", DEFAULT, &d, COMMON, NULL);
    d = buf_desc(256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); TRY("uav", DEFAULT, &d, COMMON, NULL); TRY("uav state", DEFAULT, &d, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL); TRY("uav upload", UPLOAD, &d, D3D12_RESOURCE_STATE_GENERIC_READ, NULL); d = buf_desc(256, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); TRY("render target", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); TRY("depth", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS); TRY("simultaneous", DEFAULT, &d, COMMON, NULL); d = buf_desc(256, D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE); TRY("deny srv", DEFAULT, &d, COMMON, NULL); REL(last_);
}
static void s_states(void) { // trạng thái ban đầu theo loại heap
    D3D12_RESOURCE_DESC d = buf_desc(256, 0); D3D12_CLEAR_VALUE v; if (!gpu_init()) return; memset(&v, 0, sizeof v); v.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    TRY("upload generic", UPLOAD, &d, D3D12_RESOURCE_STATE_GENERIC_READ, NULL); TRY("upload common", UPLOAD, &d, COMMON, NULL); TRY("upload copy dest", UPLOAD, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL); TRY("readback dest", READBACK, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL); TRY("readback common", READBACK, &d, COMMON, NULL); TRY("readback generic", READBACK, &d, D3D12_RESOURCE_STATE_GENERIC_READ, NULL);
    TRY("default copy dest", DEFAULT, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL); TRY("default vertex", DEFAULT, &d, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, NULL); TRY("default two writes", DEFAULT, &d, D3D12_RESOURCE_STATE_COPY_DEST | D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL); TRY("clear value on buffer", DEFAULT, &d, COMMON, &v);
    d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 16, 16, 1, 1, 0); TRY("texture in upload", UPLOAD, &d, D3D12_RESOURCE_STATE_GENERIC_READ, NULL); TRY("texture in readback", READBACK, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL); d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; TRY("row major default", DEFAULT, &d, COMMON, NULL); TRY("row major upload", UPLOAD, &d, D3D12_RESOURCE_STATE_GENERIC_READ, NULL); try_res("heap type zero", (D3D12_HEAP_TYPE)0, &d, COMMON, NULL); REL(last_);
}
static void s_texture(void) {
    static const struct { const char *n; UINT f, w, h, l, m, s, fl; } t[] = { { "plain", 28, 64, 64, 1, 1, 1, 0 }, { "mips 0", 28, 100, 30, 1, 0, 1, 0 }, { "mips 8 of 7", 28, 64, 64, 1, 8, 1, 0 }, { "width 0", 28, 0, 64, 1, 1, 1, 0 }, { "height 0", 28, 64, 0, 1, 1, 1, 0 }, { "layers 0", 28, 64, 64, 0, 1, 1, 0 }, { "width 16384", 61, 16384, 1, 1, 1, 1, 0 }, { "width 16385", 61, 16385, 1, 1, 1, 1, 0 }, { "layers 2048", 61, 1, 1, 2048, 1, 1, 0 }, { "layers 2049", 61, 1, 1, 2049, 1, 1, 0 }, { "no format", 0, 64, 64, 1, 1, 1, 0 }, { "bad format", 200, 64, 64, 1, 1, 1, 0 }, { "samples 0", 28, 64, 64, 1, 1, 0, 0 },
        { "msaa rt", 28, 64, 64, 1, 1, 4, 1 }, { "msaa no flag", 28, 64, 64, 1, 1, 4, 0 }, { "msaa mips", 28, 64, 64, 1, 2, 4, 1 }, { "msaa 3", 28, 64, 64, 1, 1, 3, 1 }, { "msaa uav", 28, 64, 64, 1, 1, 4, 5 }, { "msaa array", 28, 64, 64, 4, 1, 4, 1 }, { "rt", 28, 64, 64, 1, 1, 1, 1 }, { "rt and depth", 28, 64, 64, 1, 1, 1, 3 }, { "depth on color", 28, 64, 64, 1, 1, 1, 2 }, { "depth d32", 40, 64, 64, 1, 1, 1, 2 }, { "depth d32 no flag", 40, 64, 64, 1, 1, 1, 0 }, { "depth r32 typeless", 39, 64, 64, 1, 1, 1, 2 }, { "depth uav", 40, 64, 64, 1, 1, 1, 6 }, { "depth deny srv", 40, 64, 64, 1, 1, 1, 10 }, { "color deny srv", 28, 64, 64, 1, 1, 1, 9 }, { "depth simultaneous", 40, 64, 64, 1, 1, 1, 34 },
        { "uav", 28, 64, 64, 1, 1, 1, 4 }, { "uav srgb", 29, 64, 64, 1, 1, 1, 4 }, { "uav bc1", 71, 64, 64, 1, 1, 1, 4 }, { "rt bc1", 71, 64, 64, 1, 1, 1, 1 }, { "bc1 4x4", 71, 4, 4, 1, 1, 1, 0 }, { "bc1 6x6", 71, 6, 6, 1, 1, 1, 0 }, { "bc1 mips", 71, 64, 64, 1, 7, 1, 0 }, { "bc7 60x36", 98, 60, 36, 1, 1, 1, 0 }, { "rgb32f", 6, 64, 64, 1, 1, 1, 0 }, { "rt r9g9b9e5", 67, 64, 64, 1, 1, 1, 1 }, { "cube", 28, 64, 64, 6, 7, 1, 0 }, { "simultaneous", 28, 64, 64, 1, 1, 1, 32 }, { "flag 0x4000", 28, 64, 64, 1, 1, 1, 0x4000 } };
    D3D12_RESOURCE_DESC d; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { d = tex_desc((DXGI_FORMAT)t[i].f, t[i].w, t[i].h, t[i].l, t[i].m, (D3D12_RESOURCE_FLAGS)t[i].fl); d.SampleDesc.Count = t[i].s; TRY(t[i].n, DEFAULT, &d, COMMON, NULL); if (last_) { res_desc(last_, &d); printf("%s desc = align %lld %lldx%ux%u mips %u fmt %u samples %u flags %u\n", t[i].n, (long long)d.Alignment, (long long)d.Width, d.Height, d.DepthOrArraySize, d.MipLevels, (UINT)d.Format, d.SampleDesc.Count, (UINT)d.Flags); } }
    d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 32, 16, 8, 0, 0); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D; TRY("volume", DEFAULT, &d, COMMON, NULL); if (last_) { res_desc(last_, &d); P_NUM("volume mips", d.MipLevels); } d.DepthOrArraySize = 2049; d.MipLevels = 1; TRY("volume 2049", DEFAULT, &d, COMMON, NULL); d.DepthOrArraySize = 8; d.SampleDesc.Count = 4; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; TRY("volume msaa", DEFAULT, &d, COMMON, NULL);
    d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 32, 1, 4, 0, 0); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D; TRY("line array", DEFAULT, &d, COMMON, NULL); d.Height = 2; TRY("line height 2", DEFAULT, &d, COMMON, NULL); d.Dimension = (D3D12_RESOURCE_DIMENSION)0; TRY("dimension 0", DEFAULT, &d, COMMON, NULL); d.Dimension = (D3D12_RESOURCE_DIMENSION)9; TRY("dimension 9", DEFAULT, &d, COMMON, NULL); d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 32, 32, 1, 1, 0); d.Alignment = 4096; TRY("small align", DEFAULT, &d, COMMON, NULL); if (last_) { res_desc(last_, &d); P_NUM("small align kept", d.Alignment); } d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 1024, 1024, 1, 1, 0); d.Alignment = 4096; TRY("small align big texture", DEFAULT, &d, COMMON, NULL); REL(last_);
}
static void s_clear_value(void) {
    D3D12_CLEAR_VALUE v; D3D12_RESOURCE_DESC d; if (!gpu_init()) return; memset(&v, 0, sizeof v); v.Format = DXGI_FORMAT_R8G8B8A8_UNORM; v.Color[0] = 1;
    d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 32, 32, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); TRY("color", DEFAULT, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, &v); d.Flags = 0; TRY("no target flag", DEFAULT, &d, COMMON, &v); d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; v.Format = DXGI_FORMAT_R16_FLOAT; TRY("other format", DEFAULT, &d, COMMON, &v); v.Format = DXGI_FORMAT_UNKNOWN; TRY("format unknown", DEFAULT, &d, COMMON, &v); v.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; TRY("srgb for unorm", DEFAULT, &d, COMMON, &v); d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS; TRY("srgb for typeless", DEFAULT, &d, COMMON, &v);
    d = tex_desc(DXGI_FORMAT_R32_TYPELESS, 32, 32, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); v.Format = DXGI_FORMAT_D32_FLOAT; v.DepthStencil.Depth = 1; v.DepthStencil.Stencil = 0; TRY("depth typeless", DEFAULT, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, &v); v.Format = DXGI_FORMAT_R32_TYPELESS; TRY("typeless value", DEFAULT, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, &v); v.Format = DXGI_FORMAT_D32_FLOAT; v.DepthStencil.Depth = 2; TRY("depth 2", DEFAULT, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, &v); REL(last_);
}
static void s_misc_create(void) {
    D3D12_RESOURCE_DESC d = buf_desc(256, 0); D3D12_HEAP_PROPERTIES p = heap_props(D3D12_HEAP_TYPE_DEFAULT); void *o; ID3D12Resource *r = NULL; D3D12_HEAP_FLAGS f; if (!gpu_init()) return;
    P_HR("test only", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource, NULL)); o = (void *)(size_t)1; P_HR("wrong iid", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Fence, &o)); P_NUM("wrong iid null", o == NULL);
    P_HR("as Resource1", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource1, (void **)&r)); REL(r); P_HR("heap flag shared buffer", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_SHARED, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); if (r) { P_HR("shared props", C(r, GetHeapProperties, NULL, &f)); P_NUM("shared flags", f); } REL(r); P_HR("heap flag not zeroed", C(dev, CreateCommittedResource, &p, (D3D12_HEAP_FLAGS)0x1000, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); if (r) { C(r, GetHeapProperties, &p, &f); P_NUM("not zeroed flags", f); } REL(r);
    r = buf_new(D3D12_HEAP_TYPE_UPLOAD, 64, 0); if (r) { memset(&p, 0xEE, sizeof p); f = (D3D12_HEAP_FLAGS)0xEE; P_HR("get props", C(r, GetHeapProperties, &p, &f)); P_NUM("props type", p.Type); P_NUM("props page", p.CPUPageProperty); P_NUM("props pool", p.MemoryPoolPreference); P_NUM("props nodes", p.CreationNodeMask * 10 + p.VisibleNodeMask); P_NUM("props flags", f); REL(r); }
    p = heap_props(D3D12_HEAP_TYPE_DEFAULT); p.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; P_HR("default with page", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); REL(r); p = heap_props(D3D12_HEAP_TYPE_DEFAULT); p.CreationNodeMask = 2; p.VisibleNodeMask = 2; P_HR("node 2", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); REL(r);
    p = heap_props(D3D12_HEAP_TYPE_CUSTOM); P_HR("custom unknown page", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); REL(r); p.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; p.MemoryPoolPreference = D3D12_MEMORY_POOL_L0; P_HR("custom write back", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); if (r) { int *m = NULL; P_HR("custom map", C(r, Map, 0, NULL, (void **)&m)); P_NUM("custom zero", m ? m[5] : -1); } REL(r);
}
static void s_map(void) {
    ID3D12Resource *u, *d, *r; unsigned char *a = NULL, *b = NULL; D3D12_RANGE g; int i, nz = 0; if (!gpu_init()) return; u = buf_new(D3D12_HEAP_TYPE_UPLOAD, 4096, 0); d = buf_new(D3D12_HEAP_TYPE_DEFAULT, 4096, 0); r = buf_new(D3D12_HEAP_TYPE_READBACK, 4096, 0); if (!u || !d || !r) return;
    P_HR("upload", C(u, Map, 0, NULL, (void **)&a)); for (i = 0; a && i < 4096; i++) nz += a[i] != 0; P_NUM("upload zeroed", nz); P_NUM("upload aligned", ((size_t)a & 4095) == 0); g.Begin = g.End = 0; P_HR("upload again", C(u, Map, 0, &g, (void **)&b)); P_NUM("same address", a == b); C(u, Unmap, 0, NULL); if (a) a[7] = 9; C(u, Unmap, 0, &g); P_HR("map after unmap", C(u, Map, 0, NULL, (void **)&b)); P_NUM("address stays", a == b); P_NUM("data stays", b ? b[7] : -1); P_HR("null out", C(u, Map, 0, NULL, NULL)); b = (unsigned char *)(size_t)1; P_HR("sub 1", C(u, Map, 1, NULL, (void **)&b));
    b = (unsigned char *)(size_t)1; P_HR("default heap", C(d, Map, 0, NULL, (void **)&b)); P_HR("readback", C(r, Map, 0, NULL, (void **)&b)); for (nz = 0, i = 0; b && i < 4096; i++) nz += b[i] != 0; P_NUM("readback zeroed", nz); P_NUM("upload va set", C0(u, GetGPUVirtualAddress) != 0); P_NUM("default va set", C0(d, GetGPUVirtualAddress) != 0); P_NUM("va aligned 64K", (C0(d, GetGPUVirtualAddress) & 65535) == 0 && (C0(u, GetGPUVirtualAddress) & 65535) == 0);
    { UINT z[1024]; buf_read(d, D3D12_RESOURCE_STATE_COMMON, z, 4096); for (nz = 0, i = 0; i < 1024; i++) nz += z[i] != 0; P_NUM("default zeroed", nz); } { D3D12_RESOURCE_DESC t = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 16, 16, 1, 1, 0); ID3D12Resource *x = res_new(D3D12_HEAP_TYPE_DEFAULT, &t, COMMON, NULL); UINT z[256]; if (x) { P_NUM("texture va", C0(x, GetGPUVirtualAddress)); P_HR("texture map", C(x, Map, 0, NULL, (void **)&b)); P_HR("texture map null", C(x, Map, 0, NULL, NULL)); tex_read(x, 0, COMMON, z, sizeof z); for (nz = 0, i = 0; i < 256; i++) nz += z[i] != 0; P_NUM("texture zeroed", nz); C0(x, Release); } } REL(u); REL(d); REL(r);
}
static HRESULT try_heap(const char *n, UINT64 size, UINT64 al, D3D12_HEAP_TYPE t, UINT f, ID3D12Heap **o) { D3D12_HEAP_DESC d; HRESULT hr; memset(&d, 0, sizeof d); d.SizeInBytes = size; d.Alignment = al; d.Properties = heap_props(t); d.Flags = (D3D12_HEAP_FLAGS)f; *o = NULL; hr = C(dev, CreateHeap, &d, &IID_ID3D12Heap, (void **)o); P_HR(n, hr); return hr; }
static void s_heap(void) {
    static const struct { const char *n; UINT size, al; int t; UINT f; } t[] = { { "64K all", 65536, 0, 1, 0 }, { "size 0", 0, 0, 1, 0 }, { "size 100", 100, 0, 1, 0x44 }, { "size 70000", 70000, 0, 1, 0xC0 }, { "buffers", 65536, 65536, 1, 0xC0 }, { "non rt", 65536, 0, 1, 0x44 }, { "rt ds", 65536, 0, 1, 0x84 }, { "align 4M", 4194304, 4194304, 1, 0x84 }, { "align 4K", 65536, 4096, 1, 0xC0 }, { "align 3", 65536, 3, 1, 0xC0 }, { "deny all", 65536, 0, 1, 0xC4 }, { "upload", 65536, 0, 2, 0xC0 }, { "upload all", 65536, 0, 2, 0 }, { "readback", 65536, 0, 3, 0xC0 }, { "type 0", 65536, 0, 0, 0xC0 }, { "flag 2", 65536, 0, 1, 2 } }; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { ID3D12Heap *h; D3D12_HEAP_DESC d; try_heap(t[i].n, t[i].size, t[i].al, (D3D12_HEAP_TYPE)t[i].t, t[i].f, &h); if (!h) continue; memset(&d, 0xEE, sizeof d); ((void *(STDMETHODCALLTYPE *)(ID3D12Heap *, D3D12_HEAP_DESC *))h->lpVtbl->GetDesc)(h, &d); printf("%s desc = size %lld align %lld type %d page %d pool %d nodes %u%u flags %u\n", t[i].n, (long long)d.SizeInBytes, (long long)d.Alignment, (int)d.Properties.Type, (int)d.Properties.CPUPageProperty, (int)d.Properties.MemoryPoolPreference, d.Properties.CreationNodeMask, d.Properties.VisibleNodeMask, (UINT)d.Flags); C0(h, Release); }
}
static void place(const char *n, ID3D12Heap *h, UINT64 at, const D3D12_RESOURCE_DESC *d, D3D12_RESOURCE_STATES s) { REL(last_); P_HR(n, C(dev, CreatePlacedResource, h, at, d, s, NULL, &IID_ID3D12Resource, (void **)&last_)); }
static void s_placed(void) {
    ID3D12Heap *b, *t, *u; ID3D12Resource *x, *y; D3D12_RESOURCE_DESC d; ULONG base; UINT64 va; if (!gpu_init()) return; try_heap("buffer heap", 262144, 0, D3D12_HEAP_TYPE_DEFAULT, 0xC0, &b); try_heap("target heap", 4194304, 0, D3D12_HEAP_TYPE_DEFAULT, 0x84, &t); try_heap("upload heap", 131072, 0, D3D12_HEAP_TYPE_UPLOAD, 0xC0, &u); if (!b || !t || !u) return; base = refs(b);
    d = buf_desc(1000, 0); place("at 0", b, 0, &d, COMMON); x = last_; last_ = NULL; P_NUM("heap refs added", refs(b) - base); place("at 64K", b, 65536, &d, COMMON); y = last_; last_ = NULL; if (x && y) { va = C0(x, GetGPUVirtualAddress); P_NUM("va distance", C0(y, GetGPUVirtualAddress) - va); } REL(x); REL(y); P_NUM("heap refs after", refs(b) - base);
    place("at 256", b, 256, &d, COMMON); place("at 4096", b, 4096, &d, COMMON); place("at end", b, 262144, &d, COMMON); place("last 64K", b, 196608, &d, COMMON); d = buf_desc(262145, 0); place("too large", b, 0, &d, COMMON); d = buf_desc(262144, 0); place("whole heap", b, 0, &d, COMMON); d = buf_desc(131072, 0); place("overlap end", b, 196608, &d, COMMON);
    d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 32, 32, 1, 1, 0); place("texture in buffer heap", b, 0, &d, COMMON); place("plain texture in target heap", t, 0, &d, COMMON); d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; place("target in target heap", t, 0, &d, D3D12_RESOURCE_STATE_RENDER_TARGET); if (last_) { D3D12_HEAP_PROPERTIES p; D3D12_HEAP_FLAGS f; P_HR("placed props", C(last_, GetHeapProperties, &p, &f)); P_NUM("placed type", p.Type); P_NUM("placed flags", f); } d = buf_desc(100, 0); place("buffer in target heap", t, 0, &d, COMMON);
    place("upload common", u, 0, &d, COMMON); place("upload", u, 65536, &d, D3D12_RESOURCE_STATE_GENERIC_READ); if (last_) { int *m = NULL, *k = NULL; P_HR("upload map", C(last_, Map, 0, NULL, (void **)&m)); if (m) m[3] = 77; x = last_; last_ = NULL; place("alias", u, 65536, &d, D3D12_RESOURCE_STATE_GENERIC_READ); if (last_) { C(last_, Map, 0, NULL, (void **)&k); P_NUM("alias sees data", k ? k[3] : -1); P_NUM("alias same pointer", k == m); } REL(x); } REL(last_); REL(b); REL(t); REL(u);
}
static void s_alloc_info(void) { // cỡ ảnh tuỳ driver nên chỉ in căn lề và quan hệ; cỡ buffer do runtime quy định
    static const struct { const char *n; UINT f, w, h, m, s, fl; UINT64 al; } t[] = { { "tex", 28, 64, 64, 1, 1, 0, 0 }, { "tex small", 28, 64, 64, 1, 1, 0, 4096 }, { "tex big small", 28, 2048, 2048, 1, 1, 0, 4096 }, { "rt", 28, 64, 64, 1, 1, 1, 0 }, { "rt small", 28, 64, 64, 1, 1, 1, 4096 }, { "msaa", 28, 1024, 1024, 1, 4, 1, 0 }, { "msaa small", 28, 64, 64, 1, 4, 1, 65536 }, { "depth", 40, 256, 256, 1, 1, 2, 0 }, { "align 64K", 28, 64, 64, 1, 1, 0, 65536 }, { "bad mips", 28, 64, 64, 9, 1, 0, 0 }, { "bad width", 28, 0, 64, 1, 1, 0, 0 }, { "bad format", 0, 64, 64, 1, 1, 0, 0 }, { "bad samples", 28, 64, 64, 1, 0, 0, 0 }, { "bad align", 28, 64, 64, 1, 1, 0, 777 } }; static const UINT64 bs[] = { 1, 256, 65536, 65537, 1000000 };
    typedef void *(STDMETHODCALLTYPE *Fn)(ID3D12Device *, D3D12_RESOURCE_ALLOCATION_INFO *, UINT, UINT, const D3D12_RESOURCE_DESC *); D3D12_RESOURCE_DESC d[4]; D3D12_RESOURCE_ALLOCATION_INFO a, b; Fn f; int i; if (!gpu_init()) return; f = (Fn)dev->lpVtbl->GetResourceAllocationInfo;
    for (i = 0; i < COUNT(bs); i++) { d[0] = buf_desc(bs[i], 0); memset(&a, 0, sizeof a); f(dev, &a, 0, 1, d); P_NUM(nmi("buffer size", i), a.SizeInBytes); P_NUM(nmi("buffer align", i), a.Alignment); }
    for (i = 0; i < COUNT(t); i++) { d[0] = tex_desc((DXGI_FORMAT)t[i].f, t[i].w, t[i].h, 1, t[i].m, (D3D12_RESOURCE_FLAGS)t[i].fl); d[0].SampleDesc.Count = t[i].s; d[0].Alignment = t[i].al; memset(&a, 0, sizeof a); f(dev, &a, 0, 1, d); P_NUM(nm(t[i].n, "align"), a.Alignment); P_NUM(nm(t[i].n, "invalid"), a.SizeInBytes == ~(UINT64)0); P_NUM(nm(t[i].n, "size aligned"), a.Alignment && a.SizeInBytes % a.Alignment == 0); }
    d[0] = buf_desc(100, 0); d[1] = buf_desc(70000, 0); d[2] = buf_desc(5, 0); f(dev, &a, 0, 3, d); P_NUM("three buffers", a.SizeInBytes); f(dev, &a, 1, 1, d); P_NUM("mask 1", a.SizeInBytes); d[1] = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 64, 64, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); d[1].SampleDesc.Count = 4; f(dev, &b, 0, 2, d); P_NUM("mixed align", b.Alignment); P_NUM("mixed at least", b.SizeInBytes >= b.Alignment); d[1].Width = 0; f(dev, &b, 0, 2, d); P_NUM("one bad", b.SizeInBytes == ~(UINT64)0);
    { ID3D12Device4 *e = NULL; D3D12_RESOURCE_ALLOCATION_INFO1 g[3]; typedef void *(STDMETHODCALLTYPE *Fn1)(ID3D12Device4 *, D3D12_RESOURCE_ALLOCATION_INFO *, UINT, UINT, const D3D12_RESOURCE_DESC *, D3D12_RESOURCE_ALLOCATION_INFO1 *); if (SUCCEEDED(C(dev, QueryInterface, &IID_ID3D12Device4, (void **)&e)) && e) { d[1] = buf_desc(70000, 0); memset(g, 0, sizeof g); ((Fn1)e->lpVtbl->GetResourceAllocationInfo1)(e, &a, 0, 3, d, g); for (i = 0; i < 3; i++) { P_NUM(nmi("info1 offset", i), g[i].Offset); P_NUM(nmi("info1 size", i), g[i].SizeInBytes); P_NUM(nmi("info1 align", i), g[i].Alignment); } C0(e, Release); } }
}
static void s_residency(void) {
    ID3D12Device3 *d = NULL; ID3D12Resource *r; ID3D12Heap *h; ID3D12DescriptorHeap *q; ID3D12Pageable *p[3]; ID3D12Fence *f = NULL; D3D12_RESIDENCY_PRIORITY pr[3] = { D3D12_RESIDENCY_PRIORITY_NORMAL, D3D12_RESIDENCY_PRIORITY_HIGH, D3D12_RESIDENCY_PRIORITY_MINIMUM }; HANDLE e; UINT v[4] = { 5, 6, 7, 8 }, o[4]; if (!gpu_init()) return;
    r = buf_new(D3D12_HEAP_TYPE_DEFAULT, 65536, 0); try_heap("heap", 65536, 0, D3D12_HEAP_TYPE_DEFAULT, 0xC0, &h); q = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, 0); if (!r || !h || !q) return; p[0] = (ID3D12Pageable *)r; p[1] = (ID3D12Pageable *)h; p[2] = (ID3D12Pageable *)q; { ID3D12Resource *u = upload_new(v, 16); if (u) { barrier(r, COMMON, D3D12_RESOURCE_STATE_COPY_DEST); C(cl, CopyBufferRegion, r, 0, u, 0, 16); gpu_run(); C0(u, Release); } }
    P_HR("make resident", C(dev, MakeResident, 3, p)); P_HR("evict", C(dev, Evict, 3, p)); P_HR("evict again", C(dev, Evict, 1, p)); P_HR("resident back", C(dev, MakeResident, 3, p)); P_HR("resident once more", C(dev, MakeResident, 1, p)); buf_read(r, COMMON, o, 16); P_NUM("data survives", o[3]); P_HR("zero objects", C(dev, MakeResident, 0, NULL));
    if (SUCCEEDED(C(dev, QueryInterface, &IID_ID3D12Device3, (void **)&d)) && d) { P_HR("priority", C(d, SetResidencyPriority, 3, p, pr)); C(dev, Evict, 1, p); C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f); e = CreateEventW(NULL, FALSE, FALSE, NULL); if (f) { C(f, SetEventOnCompletion, 4, e); P_HR("enqueue", C(d, EnqueueMakeResident, D3D12_RESIDENCY_FLAG_NONE, 1, p, f, 4)); P_NUM("enqueue fence", WaitForSingleObject(e, 5000)); C0(f, Release); } CloseHandle(e); C0(d, Release); } REL(r); REL(h); REL(q);
}
static void s_subresource_io(void) { // ảnh nằm ở bộ nhớ CPU: ghi đọc bằng WriteToSubresource
    D3D12_HEAP_PROPERTIES p = heap_props(D3D12_HEAP_TYPE_CUSTOM); D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 8, 8, 1, 2, 0); ID3D12Resource *r = NULL; UINT a[64], b[64]; D3D12_BOX x; int i; HRESULT hr; if (!gpu_init()) return; p.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; p.MemoryPoolPreference = D3D12_MEMORY_POOL_L0; for (i = 0; i < 64; i++) a[i] = 0x01000000u * i + i; hr = C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_NONE, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r); P_HR("create", hr); if (!r) return;
    P_HR("map null", C(r, Map, 0, NULL, NULL)); P_HR("write", C(r, WriteToSubresource, 0, NULL, a, 32, 0)); memset(b, 0, sizeof b); P_HR("read", C(r, ReadFromSubresource, b, 32, 0, 0, NULL)); P_NUM("same", !memcmp(a, b, sizeof a)); x.left = 2; x.top = 3; x.front = 0; x.right = 4; x.bottom = 5; x.back = 1; memset(b, 0, sizeof b); P_HR("read box", C(r, ReadFromSubresource, b, 8, 0, 0, &x)); P_HEX("box", b, 16); a[0] = 0xdeadbeef; P_HR("write box", C(r, WriteToSubresource, 0, &x, a, 8, 0)); P_HR("write mip 1", C(r, WriteToSubresource, 1, NULL, a, 32, 0)); C(r, Unmap, 0, NULL); tex_read(r, 0, COMMON, b, sizeof b); P_HR("gpu sees box", b[3 * 8 + 2]); P_HR("gpu sees rest", b[63]); tex_read(r, 1, COMMON, b, sizeof b); P_HR("mip 1", b[15]); P_HR("bad sub", C(r, WriteToSubresource, 2, NULL, a, 32, 0)); C0(r, Release);
}
static void s_shared(void) {
    D3D12_HEAP_PROPERTIES p = heap_props(D3D12_HEAP_TYPE_DEFAULT); D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 16, 16, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); ID3D12Resource *r = NULL, *q = NULL; HANDLE h = NULL; if (!gpu_init()) return; P_HR("create", C(dev, CreateCommittedResource, &p, D3D12_HEAP_FLAG_SHARED, &d, COMMON, NULL, &IID_ID3D12Resource, (void **)&r)); if (!r) return; P_HR("handle", C(dev, CreateSharedHandle, (ID3D12DeviceChild *)r, NULL, GENERIC_ALL, NULL, &h)); if (h) { P_HR("open", C(dev, OpenSharedHandle, h, &IID_ID3D12Resource, (void **)&q)); if (q) { res_desc(q, &d); P_NUM("opened width", d.Width); P_NUM("opened flags", d.Flags); } P_HR("open as heap", C(dev, OpenSharedHandle, h, &IID_ID3D12Fence, (void **)&q)); CloseHandle(h); } REL(q); REL(r); h = NULL; r = buf_new(D3D12_HEAP_TYPE_DEFAULT, 64, 0); if (r) { P_HR("not shared", C(dev, CreateSharedHandle, (ID3D12DeviceChild *)r, NULL, GENERIC_ALL, NULL, &h)); if (h) CloseHandle(h); C0(r, Release); }
}
PROBE_MAIN({ "buffer", s_buffer }, { "states", s_states }, { "texture", s_texture }, { "clear_value", s_clear_value }, { "misc_create", s_misc_create }, { "map", s_map }, { "heap", s_heap }, { "placed", s_placed }, { "alloc_info", s_alloc_info }, { "residency", s_residency }, { "subresource_io", s_subresource_io }, { "shared", s_shared })
