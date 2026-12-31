// d3d12:  compute shader, UAV, hàng đợi compute và copy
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

static ID3D12Resource *u_; static UINT o_[1024];
// Chạy một compute shader với UAV gốc u0 (4 KB) và 8 hằng gốc b0; đọc kết quả về o_.
static int cs_run(const char *n, const char *src, const char *target, const UINT *k, UINT x, UINT y, UINT z) {
    D3D12_ROOT_PARAMETER p[2]; ID3D12RootSignature *r; ID3D12PipelineState *s; static const UINT none[8]; p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); p[1] = rp_const(0, 8); r = root_new(p, 2, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); s = cs_new(r, src, target); REL(u_); u_ = buf_new(D3D12_HEAP_TYPE_DEFAULT, sizeof o_, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); if (!r || !s || !u_) { P_NUM(nm(n, "built"), 0); REL(r); REL(s); return 0; }
    C(cl, SetComputeRootSignature, r); C(cl, SetPipelineState, s); C(cl, SetComputeRootUnorderedAccessView, 0, C0(u_, GetGPUVirtualAddress)); C(cl, SetComputeRoot32BitConstants, 1, 8, k ? k : none, 0); C(cl, Dispatch, x, y, z); buf_read(u_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o_, sizeof o_); REL(r); REL(s); return 1;
}
static void show(const char *n, int c) { int i; printf("%s :", n); for (i = 0; i < c; i++) printf(" %x", o_[i]); printf("\n"); }
#define H "RWByteAddressBuffer o : register(u0); cbuffer k : register(b0) { uint4 a, b; };\n"
static void s_ids(void) { if (!gpu_init()) return; if (cs_run("ids", H "[numthreads(2,3,2)] void main(uint3 g : SV_GroupID, uint3 d : SV_DispatchThreadID, uint3 t : SV_GroupThreadID, uint i : SV_GroupIndex) { uint at = (d.x + d.y * 4 + d.z * 24) * 4; o.Store(at, g.x | g.y << 4 | g.z << 8 | t.x << 12 | t.y << 16 | t.z << 20 | i << 24); }", "cs_5_0", NULL, 2, 2, 2)) show("ids", 96); if (cs_run("zero", H "[numthreads(1,1,1)] void main() { o.Store(0, 1); }", "cs_5_0", NULL, 0, 1, 1)) show("zero groups", 2); }
static void s_constants(void) { static const UINT k[8] = { 1, 2, 3, 4, 5, 6, 7, 0x3f800000 }; if (!gpu_init()) return; if (cs_run("constants", H "[numthreads(1,1,1)] void main() { o.Store4(0, a); o.Store4(16, b); o.Store(32, asuint(asfloat(b.w) * 2.5)); }", "cs_5_0", k, 1, 1, 1)) show("constants", 9); if (cs_run("constants 5_1", H "[numthreads(1,1,1)] void main() { o.Store4(0, a + b); }", "cs_5_1", k, 1, 1, 1)) show("constants 5_1", 4); }
static void s_atomics(void) { if (!gpu_init()) return; if (cs_run("atomics", H "groupshared uint s[4]; [numthreads(64,1,1)] void main(uint3 d : SV_DispatchThreadID, uint i : SV_GroupIndex) { if (i < 4) s[i] = 0; GroupMemoryBarrierWithGroupSync(); uint q; InterlockedAdd(s[0], i); InterlockedMax(s[1], i); InterlockedOr(s[2], 1u << (i & 31)); InterlockedAdd(s[3], 1, q); GroupMemoryBarrierWithGroupSync(); o.InterlockedAdd(0, 1); o.InterlockedMax(4, d.x); o.InterlockedXor(8, d.x); o.InterlockedOr(12, d.x); if (i == 0) { o.Store4(16 + d.x / 64 * 16, uint4(s[0], s[1], s[2], s[3])); uint w; o.InterlockedCompareExchange(48, 0, 77, w); } }", "cs_5_0", NULL, 2, 1, 1)) show("atomics", 13); }
static void s_math(void) { // các phép tính mà kết quả do chuẩn quy định đúng từng bit
    static const UINT k[8] = { 0x80000001, 7, 0xffffff85, 0x7f800000, 0x0000ff00, 5, 0, 0x40490fdb }; if (!gpu_init()) return;
    if (cs_run("int", H "[numthreads(1,1,1)] void main() { int i = (int)a.z; o.Store4(0, uint4(countbits(a.x), firstbithigh(b.x), firstbitlow(b.x), reversebits(a.x))); o.Store4(16, uint4(i / (int)a.y, i % (int)a.y, a.x / a.y, a.x % a.y)); o.Store4(32, uint4(a.y / b.z, a.y % b.z, a.x << 33, a.x >> 33)); o.Store4(48, uint4((uint)(i >> 2), firstbithigh(i), firstbitlow(b.z), firstbithigh(b.z))); }", "cs_5_0", k, 1, 1, 1)) show("int", 16);
    if (cs_run("float", H "[numthreads(1,1,1)] void main() { float one = b.y / 5.0, inf = asfloat(a.w), z = asfloat(b.z), p = asfloat(b.w); o.Store4(0, asuint(float4(1 / z, min(inf - inf, 1), max(inf - inf, 2), saturate(inf - inf)))); o.Store4(16, uint4((uint)inf, (uint)(-1.5 * one), (uint)(int)(-1e20 * one), (uint)p)); o.Store4(32, asuint(float4(round(2.5 * one), round(3.5 * one), trunc(-2.7 * one), floor(-2.1 * one)))); o.Store4(48, uint4(f32tof16(one), f32tof16(65536.0 * one), asuint(f16tof32(0x3555)), f32tof16(p))); o.Store4(64, uint4(isnan(inf - inf), isinf(inf), z == -z, asuint(frac(-0.25 * one)))); o.Store4(80, asuint(float4(sqrt(16.0 * one), 1 / (4.0 * one), ceil(-0.5 * one), sign(-3.0 * one)))); }", "cs_5_0", k, 1, 1, 1)) show("float", 24);
}
static void s_double(void) { D3D12_FEATURE_DATA_D3D12_OPTIONS f; if (!gpu_init()) return; memset(&f, 0, sizeof f); C(dev, CheckFeatureSupport, D3D12_FEATURE_D3D12_OPTIONS, &f, sizeof f); if (!f.DoublePrecisionFloatShaderOps) { P_SKIP("double"); return; } if (cs_run("double", H "[numthreads(1,1,1)] void main() { double d = (double)a.x * 3.0L; uint l, h; asuint(d, l, h); o.Store4(0, uint4(l, h, (uint)(float)d, d > 2.0L)); }", "cs_5_0", (const UINT[8]){ 5 }, 1, 1, 1)) show("double", 4); }
static void s_loop(void) { if (!gpu_init()) return; if (cs_run("flow", H "static const uint t[6] = { 3, 1, 4, 1, 5, 9 }; [numthreads(8,1,1)] void main(uint3 d : SV_DispatchThreadID) { uint s = 0; [loop] for (uint i = 0; i < 20; i++) { if (i == d.x) continue; if (i > 10 + d.x) break; [branch] switch (i % 4) { case 0: s += 1; break; case 1: s += t[i % 6]; break; case 2: s += 10; break; default: s ^= i; } } uint v[4] = { s, s + 1, s + 2, s + 3 }; o.Store(d.x * 4, v[d.x & 3]); }", "cs_5_0", NULL, 1, 1, 1)) show("flow", 8); }
static void s_clear_uav(void) { // xoá UAV buffer thô, có định dạng, và ảnh
    ID3D12DescriptorHeap *v, *c; ID3D12Resource *b, *t; D3D12_UNORDERED_ACCESS_VIEW_DESC d; D3D12_RESOURCE_DESC td = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 8, 8, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); UINT n[4] = { 0x11223344, 2, 3, 4 }, o[64], i; float f[4] = { 1, 0, 1, 0 }; D3D12_RECT r; if (!gpu_init()) return; v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, 1); c = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, 0); b = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); t = res_new(D3D12_HEAP_TYPE_DEFAULT, &td, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL); if (!v || !c || !b || !t) return;
    memset(&d, 0, sizeof d); d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; d.Format = DXGI_FORMAT_R32_TYPELESS; d.Buffer.FirstElement = 4; d.Buffer.NumElements = 4; d.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW; for (i = 0; i < 2; i++) C(dev, CreateUnorderedAccessView, b, NULL, &d, cpu_at(i ? c : v, 0)); d.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE; d.Format = DXGI_FORMAT_R16G16_UINT; d.Buffer.FirstElement = 10; d.Buffer.NumElements = 3; for (i = 0; i < 2; i++) C(dev, CreateUnorderedAccessView, b, NULL, &d, cpu_at(i ? c : v, 1)); d.Format = DXGI_FORMAT_R32_FLOAT; d.Buffer.FirstElement = 20; for (i = 0; i < 2; i++) C(dev, CreateUnorderedAccessView, b, NULL, &d, cpu_at(i ? c : v, 2)); for (i = 0; i < 2; i++) C(dev, CreateUnorderedAccessView, t, NULL, NULL, cpu_at(i ? c : v, 3));
    C(cl, SetDescriptorHeaps, 1, &v); C(cl, ClearUnorderedAccessViewUint, gpu_at(v, 0), cpu_at(c, 0), b, n, 0, NULL); C(cl, ClearUnorderedAccessViewUint, gpu_at(v, 1), cpu_at(c, 1), b, n, 0, NULL); C(cl, ClearUnorderedAccessViewFloat, gpu_at(v, 2), cpu_at(c, 2), b, f, 0, NULL); buf_read(b, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o, 256); memcpy(o_, o, 256); show("buffers", 26);
    C(cl, SetDescriptorHeaps, 1, &v); C(cl, ClearUnorderedAccessViewFloat, gpu_at(v, 3), cpu_at(c, 3), t, f, 0, NULL); tex_read(t, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o, sizeof o); P_HR("texture float", o[9]); r.left = 2; r.top = 1; r.right = 5; r.bottom = 3; n[0] = 0x44; f[0] = 0; C(cl, SetDescriptorHeaps, 1, &v); C(cl, ClearUnorderedAccessViewFloat, gpu_at(v, 3), cpu_at(c, 3), t, f, 1, &r); tex_read(t, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o, sizeof o); P_HR("rect inside", o[8 + 3]); P_HR("rect outside", o[0]); P_HR("rect right edge", o[8 + 5]); n[0] = 1; n[1] = 2; C(cl, SetDescriptorHeaps, 1, &v); C(cl, ClearUnorderedAccessViewUint, gpu_at(v, 3), cpu_at(c, 3), t, n, 0, NULL); tex_read(t, 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o, sizeof o); P_HR("texture uint bits", o[0]); REL(v); REL(c); REL(b); REL(t);
}
static void s_texture_uav(void) { // ghi ảnh 2D, mảng, 3D, từng mip; đọc UAV có định dạng R32
    D3D12_DESCRIPTOR_RANGE r = dr(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 5, 1); D3D12_ROOT_PARAMETER p[2]; ID3D12RootSignature *s; ID3D12PipelineState *ps; ID3D12DescriptorHeap *v; ID3D12Resource *a, *b, *c, *e; D3D12_RESOURCE_DESC d; D3D12_UNORDERED_ACCESS_VIEW_DESC w; UINT o[128]; const D3D12_RESOURCE_STATES U = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; if (!gpu_init()) return;
    p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); p[1] = rp_table(&r, 1); s = root_new(p, 2, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 5, 1); d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 8, 8, 1, 2, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); a = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, U, NULL); d = tex_desc(DXGI_FORMAT_R32_UINT, 4, 4, 3, 1, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); b = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, U, NULL); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D; d.DepthOrArraySize = 4; c = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, U, NULL); e = buf_new(D3D12_HEAP_TYPE_DEFAULT, 64, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); if (!s || !v || !a || !b || !c || !e) return;
    C(dev, CreateUnorderedAccessView, a, NULL, NULL, cpu_at(v, 0)); memset(&w, 0, sizeof w); w.Format = DXGI_FORMAT_R8G8B8A8_UNORM; w.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; w.Texture2D.MipSlice = 1; C(dev, CreateUnorderedAccessView, a, NULL, &w, cpu_at(v, 1)); memset(&w, 0, sizeof w); w.Format = DXGI_FORMAT_R32_UINT; w.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY; w.Texture2DArray.FirstArraySlice = 1; w.Texture2DArray.ArraySize = 2; C(dev, CreateUnorderedAccessView, b, NULL, &w, cpu_at(v, 2)); memset(&w, 0, sizeof w); w.Format = DXGI_FORMAT_R32_UINT; w.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D; w.Texture3D.FirstWSlice = 1; w.Texture3D.WSize = 2; C(dev, CreateUnorderedAccessView, c, NULL, &w, cpu_at(v, 3)); C(dev, CreateUnorderedAccessView, NULL, NULL, &w, cpu_at(v, 4));
    ps = cs_new(s, "RWByteAddressBuffer o : register(u0); RWTexture2D<unorm float4> a : register(u1); RWTexture2D<unorm float4> m : register(u2); RWTexture2DArray<uint> b : register(u3); RWTexture3D<uint> c : register(u4); RWTexture3D<uint> z : register(u5);\n[numthreads(8,8,1)] void main(uint3 d : SV_DispatchThreadID) { a[d.xy] = float4(d.x == 3, d.y == 2, 0, 1); m[d.xy] = float4(0, 0, 1, 1); if (d.x < 4 && d.y < 4) { b[uint3(d.xy, 0)] = d.x + 1; b[uint3(d.xy, 1)] = d.y + 100; c[uint3(d.xy, 0)] = 7 + d.x; c[uint3(d.xy, 1)] = 9; InterlockedAdd(c[uint3(0, 0, 1)], 1); z[d] = 5; } if (all(d == 0)) { uint x, y, q; b.GetDimensions(x, y, q); o.Store3(0, uint3(x, y, q)); c.GetDimensions(x, y, q); o.Store3(12, uint3(x, y, q)); z.GetDimensions(x, y, q); o.Store3(24, uint3(x, y, q)); o.Store(36, z[d]); } }", "cs_5_0"); if (!ps) return;
    C(cl, SetDescriptorHeaps, 1, &v); C(cl, SetComputeRootSignature, s); C(cl, SetPipelineState, ps); C(cl, SetComputeRootUnorderedAccessView, 0, C0(e, GetGPUVirtualAddress)); C(cl, SetComputeRootDescriptorTable, 1, gpu_at(v, 0)); C(cl, Dispatch, 1, 1, 1); uav_barrier(NULL); buf_read(e, U, o_, 64); show("sizes", 10); tex_read(a, 0, U, o, sizeof o); P_HR("2d 3 2", o[19]); P_HR("2d 0 0", o[0]); P_HR("2d 3 0", o[3]); tex_read(a, 1, U, o, sizeof o); P_HR("mip 1", o[15]); tex_read(b, 0, U, o, sizeof o); P_NUM("slice 0 untouched", o[5]); tex_read(b, 1, U, o, sizeof o); P_NUM("slice 1", o[2]); tex_read(b, 2, U, o, sizeof o); P_NUM("slice 2", o[12]); tex_read(c, 0, U, o, sizeof o); P_NUM("w 0", o[1]); P_NUM("w 1", o[16 + 1]); P_NUM("w 2", o[32 + 5]); P_NUM("w 3", o[48 + 1]); P_NUM("removed", C0(dev, GetDeviceRemovedReason)); REL(s); REL(ps); REL(v); REL(a); REL(b); REL(c); REL(e);
}
static void s_queues(void) { // compute queue và copy queue thật, nối nhau bằng fence
    ID3D12CommandQueue *q, *k; ID3D12CommandAllocator *a = NULL, *b = NULL; ID3D12GraphicsCommandList *l = NULL, *m = NULL; ID3D12CommandList *x; D3D12_ROOT_PARAMETER p = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); ID3D12RootSignature *r; ID3D12PipelineState *ps; ID3D12Resource *u, *up, *rb; UINT v[4] = { 5, 6, 7, 8 }, *o = NULL; if (!gpu_init()) return; q = queue_new(D3D12_COMMAND_LIST_TYPE_COMPUTE); k = queue_new(D3D12_COMMAND_LIST_TYPE_COPY); r = root_new(&p, 1, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); ps = cs_new(r, "RWByteAddressBuffer o : register(u0); [numthreads(4,1,1)] void main(uint3 d : SV_DispatchThreadID) { uint x; o.InterlockedAdd(d.x * 4, 1000, x); }", "cs_5_0"); u = buf_new(D3D12_HEAP_TYPE_DEFAULT, 16, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); up = upload_new(v, 16); rb = buf_new(D3D12_HEAP_TYPE_READBACK, 16, 0); if (!q || !k || !ps || !u || !up || !rb) return;
    C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_COPY, &IID_ID3D12CommandAllocator, (void **)&a); C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_COPY, a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&l); C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_COMPUTE, &IID_ID3D12CommandAllocator, (void **)&b); C(dev, CreateCommandList, 0, D3D12_COMMAND_LIST_TYPE_COMPUTE, b, ps, &IID_ID3D12GraphicsCommandList, (void **)&m); if (!l || !m) return;
    C(l, CopyBufferRegion, u, 0, up, 0, 16); P_HR("copy close", C0(l, Close)); C(m, SetComputeRootSignature, r); C(m, SetComputeRootUnorderedAccessView, 0, C0(u, GetGPUVirtualAddress)); C(m, Dispatch, 1, 1, 1); barrier_on(m, u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); C(m, CopyBufferRegion, rb, 0, u, 0, 16); P_HR("compute close", C0(m, Close)); C(q, Wait, fence, fence_at + 1); x = (ID3D12CommandList *)m; C(q, ExecuteCommandLists, 1, &x); x = (ID3D12CommandList *)l; C(k, ExecuteCommandLists, 1, &x); C(k, Signal, fence, ++fence_at); P_NUM("wait", queue_wait(q)); C(rb, Map, 0, NULL, (void **)&o); if (o) P_HEX("result", o, 16); REL(q); REL(k); REL(l); REL(m); REL(a); REL(b); REL(r); REL(ps); REL(u); REL(up); REL(rb);
}
static void s_root_views(void) { // CBV, SRV gốc có độ lệch, đổi giữa các Dispatch, SetComputeRootSignature lại thì mất tham số
    D3D12_ROOT_PARAMETER p[4]; ID3D12RootSignature *r; ID3D12PipelineState *ps; ID3D12Resource *b, *u; UINT i; char *m = NULL; if (!gpu_init()) return; p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); p[1] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_CBV, 0); p[2] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_SRV, 0); p[3] = rp_const(1, 1); r = root_new(p, 4, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); b = buf_new(D3D12_HEAP_TYPE_UPLOAD, 1024, 0); u = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); ps = cs_new(r, "RWByteAddressBuffer o : register(u0); cbuffer c : register(b0) { uint4 q; }; cbuffer d : register(b1) { uint at; }; StructuredBuffer<uint2> s : register(t0); [numthreads(1,1,1)] void main() { o.Store2(at, uint2(q.y, s[1].x)); }", "cs_5_0"); if (!r || !b || !u || !ps) return; C(b, Map, 0, NULL, (void **)&m); if (!m) return; for (i = 0; i < 256; i++) ((UINT *)m)[i] = i;
    C(cl, SetComputeRootSignature, r); C(cl, SetPipelineState, ps); C(cl, SetComputeRootUnorderedAccessView, 0, C0(u, GetGPUVirtualAddress)); for (i = 0; i < 4; i++) { C(cl, SetComputeRootConstantBufferView, 1, C0(b, GetGPUVirtualAddress) + 256 * i); C(cl, SetComputeRootShaderResourceView, 2, C0(b, GetGPUVirtualAddress) + 4 * i); C(cl, SetComputeRoot32BitConstant, 3, i * 8, 0); C(cl, Dispatch, 1, 1, 1); } C(cl, SetComputeRootUnorderedAccessView, 0, C0(u, GetGPUVirtualAddress) + 32); C(cl, SetComputeRoot32BitConstant, 3, 0, 0); C(cl, Dispatch, 1, 1, 1); buf_read(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o_, 256); show("root views", 10); REL(r); REL(b); REL(u); REL(ps);
}
PROBE_MAIN({ "ids", s_ids }, { "constants", s_constants }, { "atomics", s_atomics }, { "math", s_math }, { "double", s_double }, { "flow", s_loop }, { "clear_uav", s_clear_uav }, { "texture_uav", s_texture_uav }, { "queues", s_queues }, { "root_views", s_root_views })
