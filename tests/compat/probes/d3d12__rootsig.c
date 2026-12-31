// d3d12:  root signature 1.0 và 1.1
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

static UINT u32_at(ID3DBlob *b, SIZE_T at) { UINT v = 0xEEEEEEEE; if (b && at + 4 <= C0(b, GetBufferSize)) memcpy(&v, (char *)C0(b, GetBufferPointer) + at, 4); return v; }
static void blob_facts(const char *n, HRESULT hr, ID3DBlob *b, ID3DBlob *e, int bytes) {
    P_HR(n, hr); P_NUM(nm(n, "error blob"), e != NULL); P_NUM(nm(n, "size"), b ? (long long)C0(b, GetBufferSize) : -1); if (!b) return;
    if (bytes) { P_HEX(nm(n, "head"), (char *)C0(b, GetBufferPointer) + 20, 24); P_HEX(nm(n, "body"), (char *)C0(b, GetBufferPointer) + 44, C0(b, GetBufferSize) - 44); }
}
static void ser(const char *n, const D3D12_ROOT_SIGNATURE_DESC *d, UINT ver, int bytes, int create) {
    ID3DBlob *b = NULL, *e = NULL; HRESULT hr = D3D12SerializeRootSignature(d, (D3D_ROOT_SIGNATURE_VERSION)ver, &b, &e); blob_facts(n, hr, b, e, bytes);
    if (b && create) { ID3D12RootSignature *r = NULL; P_HR(nm(n, "create"), C(dev, CreateRootSignature, 0, C0(b, GetBufferPointer), C0(b, GetBufferSize), &IID_ID3D12RootSignature, (void **)&r)); REL(r); } REL(b); REL(e);
}
static void rs1(const char *n, const D3D12_ROOT_PARAMETER *p, UINT np, const D3D12_STATIC_SAMPLER_DESC *s, UINT ns, UINT flags, int bytes) { D3D12_ROOT_SIGNATURE_DESC d; d.NumParameters = np; d.pParameters = p; d.NumStaticSamplers = ns; d.pStaticSamplers = s; d.Flags = (D3D12_ROOT_SIGNATURE_FLAGS)flags; ser(n, &d, 1, bytes, 1); }
static D3D12_STATIC_SAMPLER_DESC sampler(UINT reg) { D3D12_STATIC_SAMPLER_DESC s; memset(&s, 0, sizeof s); s.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP; s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER; s.MaxLOD = D3D12_FLOAT32_MAX; s.ShaderRegister = reg; return s; }
static void s_valid(void) {
    D3D12_ROOT_PARAMETER p[4]; D3D12_DESCRIPTOR_RANGE r[3]; D3D12_STATIC_SAMPLER_DESC s = sampler(0); if (!gpu_init()) return;
    rs1("empty", NULL, 0, NULL, 0, 0, 1); rs1("input layout", NULL, 0, NULL, 0, 1, 1); p[0] = rp_const(0, 4); rs1("constants", p, 1, NULL, 0, 0, 1); p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_CBV, 0); p[1] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_SRV, 1); p[2] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 2); rs1("descriptors", p, 3, NULL, 0, 0, 1);
    r[0] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0); r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 2, 0); r[2] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 3); p[0] = rp_table(r, 3); p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; rs1("table", p, 1, NULL, 0, 0, 1); rs1("static sampler", NULL, 0, &s, 1, 0, 1); rs1("mixed", p, 1, &s, 1, 1, 1); p[1] = rp_const(0, 63); rs1("exactly 64", p, 2, NULL, 0, 0, 0); r[0].NumDescriptors = UINT_MAX; p[0] = rp_table(r, 1); rs1("unbounded", p, 1, NULL, 0, 0, 0);
    p[0] = rp_const(0, 4); p[1] = rp_const(0, 4); p[1].Constants.RegisterSpace = 1; rs1("same register other space", p, 2, NULL, 0, 0, 0); p[1].Constants.RegisterSpace = 0; p[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; p[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; rs1("same register other stage", p, 2, NULL, 0, 0, 0);
}
static void s_checksum(void) { // chữ ký MD5 ở 16 byte sau "DXBC"
    D3D12_ROOT_SIGNATURE_DESC d; ID3DBlob *b = NULL; UINT i, nz = 0; if (!gpu_init()) return; memset(&d, 0, sizeof d); D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &b, NULL); if (!b) return; for (i = 0; i < 4; i++) nz |= u32_at(b, 4 + 4 * i); P_NUM("checksum present", nz != 0); P_HEX("checksum", (char *)C0(b, GetBufferPointer) + 4, 16);
    { ID3D12RootSignature *r = NULL; char *q = (char *)C0(b, GetBufferPointer); q[5] ^= 1; P_HR("create with bad checksum", C(dev, CreateRootSignature, 0, q, C0(b, GetBufferSize), &IID_ID3D12RootSignature, (void **)&r)); REL(r); } REL(b);
}
static void s_invalid(void) {
    D3D12_ROOT_PARAMETER p[4]; D3D12_DESCRIPTOR_RANGE r[3]; D3D12_STATIC_SAMPLER_DESC s[2]; D3D12_ROOT_SIGNATURE_DESC d; if (!gpu_init()) return; s[0] = sampler(0); s[1] = sampler(0);
    p[0] = rp_const(0, 65); rs1("65 constants", p, 1, NULL, 0, 0, 0); p[0] = rp_const(0, 40); p[1] = rp_const(1, 25); rs1("sum 65", p, 2, NULL, 0, 0, 0); p[0] = rp_const(0, 0); rs1("0 constants", p, 1, NULL, 0, 0, 0); p[0] = rp_const(0, 1); p[1] = rp_const(0, 1); rs1("duplicate b0", p, 2, NULL, 0, 0, 0); p[1] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_CBV, 0); rs1("constants and cbv b0", p, 2, NULL, 0, 0, 0);
    r[0] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0); r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 3); p[0] = rp_table(r, 2); rs1("overlapping ranges", p, 1, NULL, 0, 0, 0); r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0); rs1("sampler with srv", p, 1, NULL, 0, 0, 0); r[0].NumDescriptors = UINT_MAX; r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0); rs1("append after unbounded", p, 1, NULL, 0, 0, 0); r[0].NumDescriptors = 0; p[0] = rp_table(r, 1); rs1("range of 0", p, 1, NULL, 0, 0, 0); p[0] = rp_table(r, 0); rs1("table of 0", p, 1, NULL, 0, 0, 0);
    r[0] = dr((D3D12_DESCRIPTOR_RANGE_TYPE)9, 1, 0); p[0] = rp_table(r, 1); rs1("range type 9", p, 1, NULL, 0, 0, 0); p[0] = rp_const(0, 1); p[0].ParameterType = (D3D12_ROOT_PARAMETER_TYPE)9; rs1("parameter type 9", p, 1, NULL, 0, 0, 0); p[0] = rp_const(0, 1); p[0].ShaderVisibility = (D3D12_SHADER_VISIBILITY)20; rs1("visibility 20", p, 1, NULL, 0, 0, 0); p[0] = rp_const(0, 1); p[0].Constants.RegisterSpace = 0xFFFFFFF0u; rs1("reserved space", p, 1, NULL, 0, 0, 0); p[0] = rp_const(0xFFFFFFFFu, 1); rs1("register max", p, 1, NULL, 0, 0, 0);
    rs1("duplicate sampler", NULL, 0, s, 2, 0, 0); s[0].MaxAnisotropy = 17; s[0].Filter = D3D12_FILTER_ANISOTROPIC; rs1("anisotropy 17", NULL, 0, s, 1, 0, 0); s[0] = sampler(0); s[0].AddressU = (D3D12_TEXTURE_ADDRESS_MODE)0; rs1("address 0", NULL, 0, s, 1, 0, 0); s[0] = sampler(0); s[0].ComparisonFunc = (D3D12_COMPARISON_FUNC)0; rs1("comparison 0", NULL, 0, s, 1, 0, 0); s[0] = sampler(0); s[0].BorderColor = (D3D12_STATIC_BORDER_COLOR)7; rs1("border 7", NULL, 0, s, 1, 0, 0); s[0] = sampler(0); s[0].MipLODBias = 40; rs1("bias 40", NULL, 0, s, 1, 0, 0); rs1("flags high", NULL, 0, NULL, 0, 0x80000000u, 0);
    memset(&d, 0, sizeof d); ser("version 0", &d, 0, 0, 0); ser("version 1.1 in old call", &d, 2, 0, 0); ser("version 99", &d, 99, 0, 0); { ID3DBlob *e = NULL; P_HR("no output", D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, NULL, &e)); REL(e); }
}
static void ver11(const char *n, const D3D12_VERSIONED_ROOT_SIGNATURE_DESC *d, int bytes) { ID3DBlob *b = NULL, *e = NULL; HRESULT hr = D3D12SerializeVersionedRootSignature(d, &b, &e); blob_facts(n, hr, b, e, bytes); if (b) { ID3D12RootSignature *r = NULL; P_HR(nm(n, "create"), C(dev, CreateRootSignature, 0, C0(b, GetBufferPointer), C0(b, GetBufferSize), &IID_ID3D12RootSignature, (void **)&r)); REL(r); } REL(b); REL(e); }
static void s_versioned(void) {
    static const struct { const char *n; int type; UINT flags; } t[] = { { "srv none", 0, 0 }, { "srv volatile", 0, 1 }, { "srv data volatile", 0, 2 }, { "srv static execute", 0, 4 }, { "srv data static", 0, 8 }, { "srv two data flags", 0, 6 }, { "srv volatile static", 0, 9 }, { "sampler volatile", 3, 1 }, { "sampler data", 3, 2 }, { "uav data static", 1, 8 }, { "bounds checks", 0, 0x10000 }, { "bad flag", 0, 0x40 } };
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC d; D3D12_ROOT_PARAMETER1 p[2]; D3D12_DESCRIPTOR_RANGE1 r; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { memset(&d, 0, sizeof d); memset(p, 0, sizeof p); memset(&r, 0, sizeof r); r.RangeType = (D3D12_DESCRIPTOR_RANGE_TYPE)t[i].type; r.NumDescriptors = 2; r.Flags = (D3D12_DESCRIPTOR_RANGE_FLAGS)t[i].flags; p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[0].DescriptorTable.NumDescriptorRanges = 1; p[0].DescriptorTable.pDescriptorRanges = &r; d.Version = D3D_ROOT_SIGNATURE_VERSION_1_1; d.Desc_1_1.NumParameters = 1; d.Desc_1_1.pParameters = p; ver11(t[i].n, &d, i < 2); }
    for (i = 0; i < 6; i++) { static const UINT f[] = { 0, 2, 4, 8, 6, 1 }; memset(&d, 0, sizeof d); memset(p, 0, sizeof p); p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p[0].Descriptor.Flags = (D3D12_ROOT_DESCRIPTOR_FLAGS)f[i]; d.Version = D3D_ROOT_SIGNATURE_VERSION_1_1; d.Desc_1_1.NumParameters = 1; d.Desc_1_1.pParameters = p; ver11(nmi("root cbv flags", (int)f[i]), &d, i == 0); }
    memset(&d, 0, sizeof d); d.Version = D3D_ROOT_SIGNATURE_VERSION_1_0; ver11("version 1.0", &d, 1); d.Version = (D3D_ROOT_SIGNATURE_VERSION)99; ver11("version 99", &d, 0);
}
static void s_create(void) {
    ID3D12RootSignature *a = NULL, *b = NULL; ID3DBlob *s = NULL; D3D12_ROOT_SIGNATURE_DESC d; D3D12_ROOT_PARAMETER p = rp_const(0, 2); unsigned char junk[64]; if (!gpu_init()) return; memset(junk, 0x5A, sizeof junk); memset(&d, 0, sizeof d); d.NumParameters = 1; d.pParameters = &p; D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &s, NULL); if (!s) return;
    P_HR("first", C(dev, CreateRootSignature, 0, C0(s, GetBufferPointer), C0(s, GetBufferSize), &IID_ID3D12RootSignature, (void **)&a)); P_HR("same blob again", C(dev, CreateRootSignature, 0, C0(s, GetBufferPointer), C0(s, GetBufferSize), &IID_ID3D12RootSignature, (void **)&b)); P_NUM("deduplicated", a == b); if (a) P_NUM("refs", refs(a)); REL(a); REL(b);
    P_HR("junk", C(dev, CreateRootSignature, 0, junk, sizeof junk, &IID_ID3D12RootSignature, (void **)&a)); P_NUM("junk null", a == NULL); REL(a); P_HR("truncated", C(dev, CreateRootSignature, 0, C0(s, GetBufferPointer), C0(s, GetBufferSize) - 4, &IID_ID3D12RootSignature, (void **)&a)); REL(a); P_HR("size 0", C(dev, CreateRootSignature, 0, C0(s, GetBufferPointer), 0, &IID_ID3D12RootSignature, (void **)&a)); REL(a); P_HR("node 2", C(dev, CreateRootSignature, 2, C0(s, GetBufferPointer), C0(s, GetBufferSize), &IID_ID3D12RootSignature, (void **)&a)); REL(a); P_HR("node 1", C(dev, CreateRootSignature, 1, C0(s, GetBufferPointer), C0(s, GetBufferSize), &IID_ID3D12RootSignature, (void **)&a)); REL(a); REL(s);
}
static void s_deserialize(void) {
    D3D12_ROOT_PARAMETER p[2]; D3D12_DESCRIPTOR_RANGE r[2]; D3D12_STATIC_SAMPLER_DESC s = sampler(3); D3D12_ROOT_SIGNATURE_DESC d; const D3D12_ROOT_SIGNATURE_DESC *o; ID3DBlob *b = NULL; ID3D12RootSignatureDeserializer *z = NULL; ID3D12VersionedRootSignatureDeserializer *v = NULL; const D3D12_VERSIONED_ROOT_SIGNATURE_DESC *q = NULL; char junk[32] = "junk"; if (!gpu_init()) return;
    r[0] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 2); r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 5); p[0] = rp_table(r, 2); p[1] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_CBV, 1); d.NumParameters = 2; d.pParameters = p; d.NumStaticSamplers = 1; d.pStaticSamplers = &s; d.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT; D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &b, NULL); if (!b) return;
    P_HR("create", D3D12CreateRootSignatureDeserializer(C0(b, GetBufferPointer), C0(b, GetBufferSize), &IID_ID3D12RootSignatureDeserializer, (void **)&z)); if (z) { o = C0(z, GetRootSignatureDesc); P_NUM("parameters", o->NumParameters); P_NUM("samplers", o->NumStaticSamplers); P_NUM("flags", o->Flags); P_NUM("ranges", o->pParameters[0].DescriptorTable.NumDescriptorRanges); P_NUM("range 0 count", o->pParameters[0].DescriptorTable.pDescriptorRanges[0].NumDescriptors); P_HR("range 1 offset", o->pParameters[0].DescriptorTable.pDescriptorRanges[1].OffsetInDescriptorsFromTableStart); P_NUM("cbv register", o->pParameters[1].Descriptor.ShaderRegister); P_NUM("sampler register", o->pStaticSamplers[0].ShaderRegister); C0(z, Release); }
    P_HR("versioned", D3D12CreateVersionedRootSignatureDeserializer(C0(b, GetBufferPointer), C0(b, GetBufferSize), &IID_ID3D12VersionedRootSignatureDeserializer, (void **)&v)); if (v) { P_NUM("native version", C0(v, GetUnconvertedRootSignatureDesc)->Version); P_HR("as 1.1", C(v, GetRootSignatureDescAtVersion, D3D_ROOT_SIGNATURE_VERSION_1_1, &q)); if (q) { P_NUM("1.1 version", q->Version); P_NUM("1.1 srv range flags", q->Desc_1_1.pParameters[0].DescriptorTable.pDescriptorRanges[0].Flags); P_NUM("1.1 uav range flags", q->Desc_1_1.pParameters[0].DescriptorTable.pDescriptorRanges[1].Flags); P_NUM("1.1 cbv flags", q->Desc_1_1.pParameters[1].Descriptor.Flags); } q = NULL; P_HR("as 1.0", C(v, GetRootSignatureDescAtVersion, D3D_ROOT_SIGNATURE_VERSION_1_0, &q)); P_NUM("1.0 version", q ? (int)q->Version : -1); q = NULL; P_HR("as 99", C(v, GetRootSignatureDescAtVersion, (D3D_ROOT_SIGNATURE_VERSION)99, &q)); C0(v, Release); }
    z = NULL; P_HR("junk", D3D12CreateRootSignatureDeserializer(junk, sizeof junk, &IID_ID3D12RootSignatureDeserializer, (void **)&z)); REL(z); P_HR("wrong iid", D3D12CreateRootSignatureDeserializer(C0(b, GetBufferPointer), C0(b, GetBufferSize), &IID_ID3D12VersionedRootSignatureDeserializer, (void **)&z)); REL(z); REL(b);
}
static const char rs_src[] = "#define RS \"RootFlags(ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT), RootConstants(num32BitConstants=2, b0), UAV(u0), DescriptorTable(SRV(t0, numDescriptors=3), visibility=SHADER_VISIBILITY_ALL), StaticSampler(s0, filter=FILTER_MIN_MAG_MIP_POINT)\"\nRWByteAddressBuffer o : register(u0); cbuffer c : register(b0) { uint a, b; };\n[RootSignature(RS)] [numthreads(1,1,1)] void main() { o.Store(0, a + b); }";
static void s_from_shader(void) { // root signature viết trong HLSL
    ID3DBlob *cs, *part = NULL, *one, *strip = NULL; ID3D12RootSignature *r = NULL; ID3D12PipelineState *ps = NULL; D3D12_COMPUTE_PIPELINE_STATE_DESC d; ID3D12Resource *u; UINT v[4]; if (!gpu_init()) return; cs = hlsl(rs_src, "main", "cs_5_0"); if (!cs) return;
    P_HR("part", D3DGetBlobPart(C0(cs, GetBufferPointer), C0(cs, GetBufferSize), D3D_BLOB_ROOT_SIGNATURE, 0, &part)); if (part) { P_NUM("part size", C0(part, GetBufferSize)); P_HR("create from part", C(dev, CreateRootSignature, 0, C0(part, GetBufferPointer), C0(part, GetBufferSize), &IID_ID3D12RootSignature, (void **)&r)); REL(r); } P_HR("create from shader", C(dev, CreateRootSignature, 0, C0(cs, GetBufferPointer), C0(cs, GetBufferSize), &IID_ID3D12RootSignature, (void **)&r)); one = hlsl(rs_src, "RS", "rootsig_1_0"); if (one) { P_NUM("rootsig_1_0 size", C0(one, GetBufferSize)); REL(one); } one = hlsl(rs_src, "RS", "rootsig_1_1"); if (one) { P_NUM("rootsig_1_1 size", C0(one, GetBufferSize)); REL(one); }
    memset(&d, 0, sizeof d); d.CS.pShaderBytecode = C0(cs, GetBufferPointer); d.CS.BytecodeLength = C0(cs, GetBufferSize); P_HR("pso without root", C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&ps)); u = buf_new(D3D12_HEAP_TYPE_DEFAULT, 16, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); if (ps && r && u) { C(cl, SetPipelineState, ps); C(cl, SetComputeRootSignature, r); C(cl, SetComputeRoot32BitConstant, 0, 30, 0); C(cl, SetComputeRoot32BitConstant, 0, 12, 1); C(cl, SetComputeRootUnorderedAccessView, 1, C0(u, GetGPUVirtualAddress)); C(cl, Dispatch, 1, 1, 1); buf_read(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, v, 16); P_NUM("result", v[0]); }
    P_HR("strip", D3DStripShader(C0(cs, GetBufferPointer), C0(cs, GetBufferSize), D3DCOMPILER_STRIP_ROOT_SIGNATURE, &strip)); if (strip) { REL(ps); d.CS.pShaderBytecode = C0(strip, GetBufferPointer); d.CS.BytecodeLength = C0(strip, GetBufferSize); P_HR("stripped without root", C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&ps)); } REL(strip); REL(part); REL(cs); REL(r); REL(ps); REL(u);
}
PROBE_MAIN({ "valid", s_valid }, { "checksum", s_checksum }, { "invalid", s_invalid }, { "versioned", s_versioned }, { "create", s_create }, { "deserialize", s_deserialize }, { "from_shader", s_from_shader })
