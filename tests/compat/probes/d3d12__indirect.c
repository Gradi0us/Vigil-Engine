// d3d12:  command signature và ExecuteIndirect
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

static ID3D12RootSignature *rs_; static ID3D12PipelineState *cs_; static UINT o_[64];
static int init(void) { D3D12_ROOT_PARAMETER p[4]; if (!gpu_init()) return 0; if (!rs_) { p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); p[1] = rp_const(0, 4); p[2] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_CBV, 1); p[3] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_SRV, 0); rs_ = root_new(p, 4, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); if (!rs_) return 0; cs_ = cs_new(rs_, "RWByteAddressBuffer o : register(u0); cbuffer k : register(b0) { uint4 a; }; cbuffer c : register(b1) { uint q; }; StructuredBuffer<uint> s : register(t0); [numthreads(1,1,1)] void main(uint3 g : SV_GroupID) { uint x; o.InterlockedAdd(a.x * 8, 1, x); o.InterlockedAdd(a.x * 8 + 4, a.y + q * 100 + s[0] * 1000, x); }", "cs_5_0"); } return rs_ && cs_; }
static HRESULT sig(const char *n, const D3D12_INDIRECT_ARGUMENT_DESC *a, UINT c, UINT stride, ID3D12RootSignature *r, ID3D12CommandSignature **o) { D3D12_COMMAND_SIGNATURE_DESC d; HRESULT hr; memset(&d, 0, sizeof d); d.ByteStride = stride; d.NumArgumentDescs = c; d.pArgumentDescs = a; *o = NULL; hr = C(dev, CreateCommandSignature, &d, r, &IID_ID3D12CommandSignature, (void **)o); P_HR(n, hr); return hr; }
static D3D12_INDIRECT_ARGUMENT_DESC arg(D3D12_INDIRECT_ARGUMENT_TYPE t, UINT a, UINT b, UINT c) { D3D12_INDIRECT_ARGUMENT_DESC d; memset(&d, 0, sizeof d); d.Type = t; if (t == D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT) { d.Constant.RootParameterIndex = a; d.Constant.DestOffsetIn32BitValues = b; d.Constant.Num32BitValuesToSet = c; } else d.ConstantBufferView.RootParameterIndex = a; return d; }
#define DISPATCH arg(D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH, 0, 0, 0)
#define CONST_(a, b, c) arg(D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT, a, b, c)
static void s_signature(void) {
    D3D12_INDIRECT_ARGUMENT_DESC a[4]; ID3D12CommandSignature *s; if (!init()) return; a[0] = DISPATCH; sig("dispatch", a, 1, 12, NULL, &s); if (s) P_NUM("refs", refs(s)); REL(s); sig("dispatch wide stride", a, 1, 64, NULL, &s); REL(s); sig("dispatch short stride", a, 1, 8, NULL, &s); REL(s); sig("dispatch odd stride", a, 1, 14, NULL, &s); REL(s); sig("dispatch with root", a, 1, 12, rs_, &s); REL(s); sig("no arguments", a, 0, 12, NULL, &s); REL(s); sig("stride 0", a, 1, 0, NULL, &s); REL(s); a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW, 0, 0, 0); sig("draw", a, 1, 16, NULL, &s); REL(s); a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, 0, 0, 0); sig("draw indexed", a, 1, 20, NULL, &s); REL(s);
    a[0] = DISPATCH; a[1] = DISPATCH; sig("two dispatches", a, 2, 24, NULL, &s); REL(s); a[0] = CONST_(1, 0, 2); sig("constants without draw", a, 1, 8, rs_, &s); REL(s); a[1] = DISPATCH; sig("constants", a, 2, 20, rs_, &s); REL(s); sig("constants no root", a, 2, 20, NULL, &s); REL(s); a[0] = CONST_(1, 3, 2); sig("constants past end", a, 2, 20, rs_, &s); REL(s); a[0] = CONST_(0, 0, 1); sig("constants on uav", a, 2, 16, rs_, &s); REL(s); a[0] = CONST_(9, 0, 1); sig("constants index 9", a, 2, 16, rs_, &s); REL(s); a[0] = CONST_(1, 0, 0); sig("constants none", a, 2, 12, rs_, &s); REL(s); a[0] = CONST_(1, 0, 1); a[1] = CONST_(1, 1, 1); a[2] = DISPATCH; sig("two constants", a, 3, 20, rs_, &s); REL(s); a[1] = a[0]; sig("same constant twice", a, 3, 20, rs_, &s); REL(s);
    a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW, 2, 0, 0); a[1] = DISPATCH; sig("cbv", a, 2, 20, rs_, &s); REL(s); sig("cbv stride 24", a, 2, 24, rs_, &s); REL(s); a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW, 1, 0, 0); sig("cbv on constants", a, 2, 20, rs_, &s); REL(s); a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW, 0, 0, 0); a[1] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW, 0, 0, 0); sig("vertex buffer", a, 2, 32, NULL, &s); REL(s); a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW, 0, 0, 0); a[1] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, 0, 0, 0); sig("index buffer", a, 2, 36, NULL, &s); REL(s); a[0] = arg((D3D12_INDIRECT_ARGUMENT_TYPE)50, 0, 0, 0); sig("type 50", a, 1, 16, NULL, &s); REL(s); a[0] = DISPATCH; { D3D12_COMMAND_SIGNATURE_DESC d; memset(&d, 0, sizeof d); d.ByteStride = 12; d.NumArgumentDescs = 1; d.pArgumentDescs = a; P_HR("test only", C(dev, CreateCommandSignature, &d, NULL, &IID_ID3D12CommandSignature, NULL)); d.NodeMask = 2; P_HR("node 2", C(dev, CreateCommandSignature, &d, NULL, &IID_ID3D12CommandSignature, (void **)&s)); REL(s); }
}
static void ready(ID3D12Resource *u, ID3D12Resource *c) { C(cl, SetComputeRootSignature, rs_); C(cl, SetPipelineState, cs_); C(cl, SetComputeRootUnorderedAccessView, 0, C0(u, GetGPUVirtualAddress)); C(cl, SetComputeRootConstantBufferView, 2, C0(c, GetGPUVirtualAddress)); C(cl, SetComputeRootShaderResourceView, 3, C0(c, GetGPUVirtualAddress) + 256); { UINT k[4] = { 7, 9, 0, 0 }; C(cl, SetComputeRoot32BitConstants, 1, 4, k, 0); } }
static void show(const char *n, ID3D12Resource *u) { int i; buf_read(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o_, 64); printf("%s :", n); for (i = 0; i < 16; i++) printf(" %u", o_[i]); printf("\n"); }
static ID3D12Resource *fresh(ID3D12Resource *u) { REL(u); return buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); }
static void s_dispatch(void) {
    static const UINT args[] = { 2, 1, 1, 0, 1, 1, 3, 2, 1, 9, 9, 9 }, counts[] = { 1, 100, 0, 2 }; ID3D12CommandSignature *s; D3D12_INDIRECT_ARGUMENT_DESC a = DISPATCH; ID3D12Resource *u = NULL, *b, *c, *n; UINT zero[128] = { 0 }; if (!init()) return; if (FAILED(sig("signature", &a, 1, 12, NULL, &s))) return; b = upload_new(args, sizeof args); n = upload_new(counts, sizeof counts); c = upload_new(zero, sizeof zero); u = fresh(u); if (!b || !n || !c || !u) return;
    ready(u, c); C(cl, ExecuteIndirect, s, 3, b, 0, NULL, 0); show("three", u); u = fresh(u); ready(u, c); C(cl, ExecuteIndirect, s, 3, b, 0, n, 0); show("count 1", u); u = fresh(u); ready(u, c); C(cl, ExecuteIndirect, s, 2, b, 12, n, 4); show("count clamped", u); u = fresh(u); ready(u, c); C(cl, ExecuteIndirect, s, 3, b, 0, n, 8); show("count 0", u); u = fresh(u); ready(u, c); C(cl, ExecuteIndirect, s, 0, b, 0, NULL, 0); show("max 0", u); REL(s); REL(b); REL(n); REL(c); REL(u);
}
static void s_constants(void) { // đổi hằng gốc theo từng lệnh, sau khi đã có pipeline dùng root signature này
    struct { UINT k[2]; UINT d[3]; } arg_[3] = { { { 0, 11 }, { 1, 1, 1 } }, { { 1, 22 }, { 2, 1, 1 } }, { { 2, 33 }, { 1, 1, 3 } } }; UINT count = 2, zero[128] = { 0 }; D3D12_INDIRECT_ARGUMENT_DESC a[2]; ID3D12CommandSignature *s; ID3D12Resource *u = NULL, *b, *c, *n; if (!init()) return; a[0] = CONST_(1, 0, 2); a[1] = DISPATCH; if (FAILED(sig("signature", a, 2, 20, rs_, &s))) return; b = upload_new(arg_, sizeof arg_); n = upload_new(&count, 4); c = upload_new(zero, sizeof zero); u = fresh(u); if (!b || !n || !c || !u) return; ready(u, c); C(cl, ExecuteIndirect, s, 3, b, 0, NULL, 0); show("constants", u); u = fresh(u); ready(u, c); C(cl, ExecuteIndirect, s, 3, b, 0, n, 0); show("constants with count", u); REL(s); REL(b); REL(n); REL(c); REL(u);
}
static void s_views(void) { // đổi CBV và SRV gốc theo từng lệnh
    ID3D12Resource *u = NULL, *b, *c; UINT data[256] = { 0 }, args[2][7]; D3D12_INDIRECT_ARGUMENT_DESC a[3]; ID3D12CommandSignature *s; UINT i; if (!init()) return; data[0] = 1; data[64] = 2; data[128] = 3; data[192] = 4; c = upload_new(data, sizeof data); u = fresh(u); if (!c || !u) return; memset(args, 0, sizeof args); for (i = 0; i < 2; i++) { UINT64 v[2]; v[0] = C0(c, GetGPUVirtualAddress) + 256 * i; v[1] = C0(c, GetGPUVirtualAddress) + 512 + 256 * i; memcpy(args[i], v, 16); args[i][4] = i + 1; args[i][5] = args[i][6] = 1; } b = upload_new(args, sizeof args); a[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW, 2, 0, 0); a[1] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW, 3, 0, 0); a[2] = DISPATCH; if (!b || FAILED(sig("signature", a, 3, 28, rs_, &s))) return; ready(u, c); C(cl, ExecuteIndirect, s, 2, b, 0, NULL, 0); show("views", u); REL(s); REL(b); REL(c); REL(u);
}
static void s_gpu_written(void) { // tham số do chính compute shader viết ra, như dựng hình bằng GPU
    static const char src[] = "RWByteAddressBuffer o : register(u0); [numthreads(4,1,1)] void main(uint3 d : SV_DispatchThreadID) { o.Store3(d.x * 12, uint3(d.x + 1, 1, 1)); if (d.x == 0) o.Store(64, 3); }"; ID3D12PipelineState *w; ID3D12CommandSignature *s; D3D12_INDIRECT_ARGUMENT_DESC a = DISPATCH; ID3D12Resource *u = NULL, *b, *c; UINT zero[128] = { 0 }; if (!init()) return; w = cs_new(rs_, src, "cs_5_0"); b = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); c = upload_new(zero, sizeof zero); u = fresh(u); if (!w || !b || !c || !u || FAILED(sig("signature", &a, 1, 12, NULL, &s))) return; ready(b, c); C(cl, SetPipelineState, w); C(cl, Dispatch, 1, 1, 1); barrier(b, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT); ready(u, c); C(cl, ExecuteIndirect, s, 4, b, 0, b, 64); show("gpu written", u); REL(w); REL(s); REL(b); REL(c); REL(u);
}
static void s_draw(void) { // vẽ gián tiếp: thường, có chỉ số, có đổi vertex buffer
    static const char vs[] = "float4 main(float2 p : POSITION, uint i : SV_InstanceID) : SV_Position { return float4((p.x + i * 2) / 4 - 1, 1 - p.y / 4, 0, 1); }", ps[] = "float4 main() : SV_Target { return 1; }"; static const D3D12_INPUT_ELEMENT_DESC e = { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }; static const float q[2][8] = { { 0, 0, 2, 0, 0, 2, 2, 2 }, { 0, 4, 2, 4, 0, 6, 2, 6 } }; static const USHORT ix[] = { 0, 1, 2, 2, 1, 3 };
    ID3D12RootSignature *r; ID3DBlob *a, *b; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 8, 8, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); ID3D12Resource *t, *vb, *ib, *args; ID3D12DescriptorHeap *h; D3D12_VERTEX_BUFFER_VIEW v; D3D12_INDEX_BUFFER_VIEW iv; UINT m[64], x[32]; ID3D12CommandSignature *s; D3D12_INDIRECT_ARGUMENT_DESC ad[2]; int k; if (!gpu_init()) return;
    r = root_new(NULL, 0, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT); a = hlsl(vs, "main", "vs_5_0"); b = hlsl(ps, "main", "ps_5_0"); if (!r || !a || !b) return; gfx_desc(&g, r, a, b, DXGI_FORMAT_R8G8B8A8_UNORM); g.InputLayout.pInputElementDescs = &e; g.InputLayout.NumElements = 1; p = gfx_new(&g); t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL); h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, 0); vb = upload_new(q, sizeof q); ib = upload_new(ix, sizeof ix); if (!p || !t || !h || !vb || !ib) return; C(dev, CreateRenderTargetView, t, NULL, cpu_at(h, 0)); v.BufferLocation = C0(vb, GetGPUVirtualAddress); v.SizeInBytes = 32; v.StrideInBytes = 8; iv.BufferLocation = C0(ib, GetGPUVirtualAddress); iv.SizeInBytes = sizeof ix; iv.Format = DXGI_FORMAT_R16_UINT;
    for (k = 0; k < 3; k++) { static const char *const n[] = { "draw", "indexed", "vertex buffer" }; float z[4] = { 0 }; D3D12_CPU_DESCRIPTOR_HANDLE c = cpu_at(h, 0); UINT stride, i, y; memset(x, 0, sizeof x); if (k == 0) { ad[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW, 0, 0, 0); stride = 16; x[0] = 4; x[1] = 2; x[4] = 3; x[5] = 1; x[6] = 1; x[7] = 3; } else if (k == 1) { ad[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, 0, 0, 0); stride = 20; x[0] = 6; x[1] = 1; x[5] = 3; x[6] = 1; x[7] = 3; x[9] = 2; } else { ad[0] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW, 0, 0, 0); ad[1] = arg(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW, 0, 0, 0); stride = 32; for (i = 0; i < 2; i++) { D3D12_VERTEX_BUFFER_VIEW w = v; w.BufferLocation += 32 * i; memcpy(x + i * 8, &w, 16); x[i * 8 + 4] = 4; x[i * 8 + 5] = i + 1; } }
        args = upload_new(x, sizeof x); if (!args || FAILED(sig(n[k], ad, k == 2 ? 2 : 1, stride, NULL, &s))) continue; C(cl, ClearRenderTargetView, c, z, 0, NULL); C(cl, SetGraphicsRootSignature, r); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 1, &c, FALSE, NULL); view_set(8, 8); C(cl, IASetPrimitiveTopology, k == 1 ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); C(cl, IASetVertexBuffers, 0, 1, &v); C(cl, IASetIndexBuffer, &iv); C(cl, ExecuteIndirect, s, 2, args, 0, NULL, 0); tex_read(t, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, m, sizeof m); for (y = 0; y < 8; y++) { printf("%s row %u :", n[k], y); for (i = 0; i < 8; i++) printf(" %d", m[y * 8 + i] != 0); printf("\n"); } REL(s); REL(args); } REL(r); REL(a); REL(b); REL(p); REL(t); REL(h); REL(vb); REL(ib);
}
PROBE_MAIN({ "signature", s_signature }, { "dispatch", s_dispatch }, { "constants", s_constants }, { "views", s_views }, { "gpu_written", s_gpu_written }, { "draw", s_draw })
