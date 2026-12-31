// d3d12:  vẽ và đọc lại điểm ảnh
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

#define RGBA8 DXGI_FORMAT_R8G8B8A8_UNORM
#define RT D3D12_RESOURCE_STATE_RENDER_TARGET
static const char full_vs[] = "float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0.5, 1); }";
static const char const_ps[] = "cbuffer k : register(b0) { float4 c; }; float4 main() : SV_Target { return c; }";
typedef struct { ID3D12Resource *t; ID3D12DescriptorHeap *h; D3D12_CPU_DESCRIPTOR_HANDLE v; } Tgt;
static ID3D12RootSignature *rs_; static ID3DBlob *vs_, *ps_; static UINT px[64 * 64 * 4];
static int init(void) { D3D12_ROOT_PARAMETER p = rp_const(0, 8); if (!gpu_init()) return 0; if (!rs_) { rs_ = root_new(&p, 1, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT); vs_ = hlsl(full_vs, "main", "vs_5_0"); ps_ = hlsl(const_ps, "main", "ps_5_0"); } return rs_ && vs_ && ps_; }
static int target(Tgt *o, DXGI_FORMAT f, UINT w, UINT h, UINT samples) { D3D12_RESOURCE_DESC d = tex_desc(f, w, h, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); d.SampleDesc.Count = samples; o->t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, RT, NULL); o->h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, 0); if (!o->t || !o->h) return 0; o->v = cpu_at(o->h, 0); C(dev, CreateRenderTargetView, o->t, NULL, o->v); return 1; }
static int depth(Tgt *o, DXGI_FORMAT f, UINT w, UINT h) { D3D12_RESOURCE_DESC d = tex_desc(f, w, h, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); o->t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_DEPTH_WRITE, NULL); o->h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, 0); if (!o->t || !o->h) return 0; o->v = cpu_at(o->h, 0); C(dev, CreateDepthStencilView, o->t, NULL, o->v); return 1; }
static void drop(Tgt *o) { REL(o->t); REL(o->h); }
static void clear(Tgt *o, float r, float g, float b, float a) { float c[4]; c[0] = r; c[1] = g; c[2] = b; c[3] = a; C(cl, ClearRenderTargetView, o->v, c, 0, NULL); }
static void color(float r, float g, float b, float a) { float c[4]; c[0] = r; c[1] = g; c[2] = b; c[3] = a; C(cl, SetGraphicsRoot32BitConstants, 0, 4, c, 0); }
static void begin(Tgt *o, Tgt *z, ID3D12PipelineState *p, UINT w, UINT h) { C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 1, &o->v, FALSE, z ? &z->v : NULL); view_set(w, h); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); }
static void grid(const char *n, UINT w, UINT h) { UINT x, y; for (y = 0; y < h; y++) { printf("%s row %u :", n, y); for (x = 0; x < w; x++) printf(" %08x", px[y * w + x]); printf("\n"); } }
static int count(UINT v, UINT n) { UINT i, k = 0; for (i = 0; i < n; i++) k += px[i] == v; return (int)k; }
static void s_clear(void) {
    Tgt t; D3D12_RECT r[2]; float c[4] = { 0, 1, 0, 1 }; if (!init() || !target(&t, RGBA8, 8, 8, 1)) return; clear(&t, 1, 0, 0, 1); tex_read(t.t, 0, RT, px, 256); P_NUM("full", count(0xff0000ff, 64)); r[0].left = 1; r[0].top = 2; r[0].right = 4; r[0].bottom = 5; r[1].left = 6; r[1].top = 6; r[1].right = 20; r[1].bottom = 20; C(cl, ClearRenderTargetView, t.v, c, 2, r); tex_read(t.t, 0, RT, px, 256); grid("rects", 8, 8); clear(&t, -1, 2, 0, 5); tex_read(t.t, 0, RT, px, 256); P_HR("clamped", px[0]); drop(&t);
    if (target(&t, DXGI_FORMAT_R32G32B32A32_FLOAT, 2, 2, 1)) { clear(&t, -1.5f, 2, 1e10f, 0.25f); tex_read(t.t, 0, RT, px, 64); P_HEX("float", px, 16); drop(&t); } if (target(&t, DXGI_FORMAT_R16G16B16A16_FLOAT, 2, 2, 1)) { clear(&t, -1.5f, 2, 0.5f, 65504); tex_read(t.t, 0, RT, px, 32); P_HEX("half", px, 8); drop(&t); } if (target(&t, DXGI_FORMAT_R8G8B8A8_UINT, 2, 2, 1)) { clear(&t, 7, 255, 1, 0); tex_read(t.t, 0, RT, px, 16); P_HR("uint", px[0]); drop(&t); } if (target(&t, DXGI_FORMAT_B8G8R8A8_UNORM, 2, 2, 1)) { clear(&t, 1, 0, 0, 1); tex_read(t.t, 0, RT, px, 16); P_HR("bgra", px[0]); drop(&t); } if (target(&t, DXGI_FORMAT_R10G10B10A2_UNORM, 2, 2, 1)) { clear(&t, 1, 0, 1, 1); tex_read(t.t, 0, RT, px, 16); P_HR("rgb10a2", px[0]); drop(&t); } if (target(&t, DXGI_FORMAT_R11G11B10_FLOAT, 2, 2, 1)) { clear(&t, 1, 0.5f, 2, 1); tex_read(t.t, 0, RT, px, 16); P_HR("r11g11b10", px[0]); drop(&t); } if (target(&t, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 2, 2, 1)) { clear(&t, 1, 0, 1, 0); tex_read(t.t, 0, RT, px, 16); P_HR("srgb ends", px[0]); drop(&t); }
}
static void s_draw(void) {
    Tgt t; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; D3D12_RECT r; D3D12_VIEWPORT v; if (!init() || !target(&t, RGBA8, 8, 8, 1)) return; gfx_desc(&g, rs_, vs_, ps_, RGBA8); p = gfx_new(&g); if (!p) return; clear(&t, 0, 0, 0, 0); begin(&t, NULL, p, 8, 8); color(1, 0, 1, 1); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); P_NUM("covers all", count(0xffff00ff, 64));
    clear(&t, 0, 0, 0, 0); begin(&t, NULL, p, 8, 8); color(0, 1, 0, 1); r.left = 2; r.top = 1; r.right = 5; r.bottom = 7; C(cl, RSSetScissorRects, 1, &r); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); grid("scissor", 8, 8); clear(&t, 0, 0, 0, 0); begin(&t, NULL, p, 8, 8); color(0, 0, 1, 1); v.TopLeftX = 4; v.TopLeftY = 2; v.Width = 3; v.Height = 4; v.MinDepth = 0; v.MaxDepth = 1; C(cl, RSSetViewports, 1, &v); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); grid("viewport", 8, 8);
    /* không đặt scissor: D3D12 coi khung cắt là rỗng */ clear(&t, 0, 0, 0, 0); C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 1, &t.v, FALSE, NULL); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); v.TopLeftX = v.TopLeftY = 0; v.Width = v.Height = 8; C(cl, RSSetViewports, 1, &v); color(1, 1, 1, 1); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); P_NUM("no scissor set", count(0xffffffff, 64)); clear(&t, 0, 0, 0, 0); begin(&t, NULL, p, 8, 8); color(1, 1, 1, 1); C(cl, DrawInstanced, 2, 1, 0, 0); C(cl, DrawInstanced, 3, 0, 0, 0); C(cl, DrawInstanced, 0, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); P_NUM("degenerate draws", count(0, 64)); REL(p); drop(&t);
}
static void s_input(void) { // đỉnh, chỉ số, nhiều bản, độ lệch đầu, dải tam giác có cắt
    static const char vs[] = "struct I { float2 p : POSITION; float4 c : COLOR; float2 o : OFFSET; uint v : SV_VertexID; uint n : SV_InstanceID; }; struct O { float4 p : SV_Position; nointerpolation float4 c : COLOR; }; O main(I i) { O o; o.p = float4((i.p + i.o) / 4 - 1, 0, 1); o.p.y = -o.p.y; o.c = float4(i.c.rg, i.n / 255.0 + i.v * 16 / 255.0, 1); return o; }", ps[] = "float4 main(float4 p : SV_Position, nointerpolation float4 c : COLOR) : SV_Target { return c; }";
    static const D3D12_INPUT_ELEMENT_DESC e[] = { { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "OFFSET", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 } }; typedef struct { float x, y; UINT c; } V;
    static const V quad[] = { { 0, 0, 0xffffffff }, { 0, 0, 0xff }, { 2, 0, 0xff }, { 0, 2, 0xff }, { 2, 2, 0xff00 } }; static const float off[] = { 0, 0, 4, 0, 0, 4, 4, 4 }; static const USHORT ix[] = { 0, 1, 2, 2, 1, 3, 0, 1, 2, 0xffff, 1, 3, 2 }; static const UINT ix32[] = { 1, 2, 3, 3, 2, 4 };
    Tgt t; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p, *q; ID3DBlob *a, *b; ID3D12Resource *vb, *ob, *ib, *i4; D3D12_VERTEX_BUFFER_VIEW v[2]; D3D12_INDEX_BUFFER_VIEW i; if (!init() || !target(&t, RGBA8, 8, 8, 1)) return; a = hlsl(vs, "main", "vs_5_0"); b = hlsl(ps, "main", "ps_5_0"); if (!a || !b) return; gfx_desc(&g, rs_, a, b, RGBA8); g.InputLayout.pInputElementDescs = e; g.InputLayout.NumElements = 3; p = gfx_new(&g); g.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF; q = gfx_new(&g); vb = upload_new(quad, sizeof quad); ob = upload_new(off, sizeof off); ib = upload_new(ix, sizeof ix); i4 = upload_new(ix32, sizeof ix32); if (!p || !q || !vb || !ob || !ib || !i4) return;
    v[0].BufferLocation = C0(vb, GetGPUVirtualAddress); v[0].SizeInBytes = sizeof quad; v[0].StrideInBytes = sizeof(V); v[1].BufferLocation = C0(ob, GetGPUVirtualAddress); v[1].SizeInBytes = sizeof off; v[1].StrideInBytes = 8; i.BufferLocation = C0(ib, GetGPUVirtualAddress); i.SizeInBytes = sizeof ix; i.Format = DXGI_FORMAT_R16_UINT;
#define GO(name, ps, topo, draw) clear(&t, 0, 0, 0, 0); begin(&t, NULL, ps, 8, 8); C(cl, IASetPrimitiveTopology, topo); C(cl, IASetVertexBuffers, 0, 2, v); C(cl, IASetIndexBuffer, &i); draw; tex_read(t.t, 0, RT, px, 256); grid(name, 8, 8)
    GO("instanced", p, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, C(cl, DrawInstanced, 4, 3, 1, 1)); GO("indexed", p, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, C(cl, DrawIndexedInstanced, 6, 1, 0, 1, 3)); GO("indexed two", p, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, C(cl, DrawIndexedInstanced, 3, 4, 3, 1, 0)); GO("strip cut", q, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, C(cl, DrawIndexedInstanced, 7, 2, 6, 1, 0)); i.BufferLocation = C0(i4, GetGPUVirtualAddress); i.SizeInBytes = sizeof ix32; i.Format = DXGI_FORMAT_R32_UINT; GO("32 bit index", p, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, C(cl, DrawIndexedInstanced, 6, 1, 0, 0, 2)); GO("list of points", p, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, C(cl, IASetIndexBuffer, NULL); C(cl, DrawIndexedInstanced, 6, 1, 0, 0, 0)); REL(p); REL(q); REL(a); REL(b); REL(vb); REL(ob); REL(ib); REL(i4); drop(&t);
}
static void s_blend(void) { // số dạng 0.5, 0.25 nên kết quả chính xác trong R16G16B16A16_FLOAT
    static const struct { const char *n; int s, d, o, sa, da, oa, m; } b[] = { { "alpha", D3D12_BLEND_SRC_ALPHA, D3D12_BLEND_INV_SRC_ALPHA, 1, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, 1, 15 }, { "add", D3D12_BLEND_ONE, D3D12_BLEND_ONE, 1, D3D12_BLEND_ONE, D3D12_BLEND_ONE, 1, 15 }, { "subtract", D3D12_BLEND_ONE, D3D12_BLEND_ONE, 2, D3D12_BLEND_ONE, D3D12_BLEND_ONE, 3, 15 }, { "min max", D3D12_BLEND_ZERO, D3D12_BLEND_ZERO, 4, D3D12_BLEND_ZERO, D3D12_BLEND_ZERO, 5, 15 }, { "factor", D3D12_BLEND_BLEND_FACTOR, D3D12_BLEND_INV_BLEND_FACTOR, 1, D3D12_BLEND_BLEND_FACTOR, D3D12_BLEND_ZERO, 1, 15 }, { "multiply", D3D12_BLEND_DEST_COLOR, D3D12_BLEND_ZERO, 1, D3D12_BLEND_DEST_ALPHA, D3D12_BLEND_ZERO, 1, 15 }, { "mask gb", D3D12_BLEND_ONE, D3D12_BLEND_ZERO, 1, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, 1, 6 }, { "alpha sat", D3D12_BLEND_SRC_ALPHA_SAT, D3D12_BLEND_ONE, 1, D3D12_BLEND_SRC_ALPHA_SAT, D3D12_BLEND_ZERO, 1, 15 } };
    static const float f[4] = { 0.5f, 0.25f, 1, 0.5f }; Tgt t; int i; if (!init() || !target(&t, DXGI_FORMAT_R16G16B16A16_FLOAT, 4, 4, 1)) return;
    for (i = 0; i < COUNT(b); i++) { D3D12_GRAPHICS_PIPELINE_STATE_DESC g; D3D12_RENDER_TARGET_BLEND_DESC *q; ID3D12PipelineState *p; gfx_desc(&g, rs_, vs_, ps_, DXGI_FORMAT_R16G16B16A16_FLOAT); q = &g.BlendState.RenderTarget[0]; q->BlendEnable = TRUE; q->SrcBlend = (D3D12_BLEND)b[i].s; q->DestBlend = (D3D12_BLEND)b[i].d; q->BlendOp = (D3D12_BLEND_OP)b[i].o; q->SrcBlendAlpha = (D3D12_BLEND)b[i].sa; q->DestBlendAlpha = (D3D12_BLEND)b[i].da; q->BlendOpAlpha = (D3D12_BLEND_OP)b[i].oa; q->RenderTargetWriteMask = (UINT8)b[i].m; p = gfx_new(&g); if (!p) continue; clear(&t, 0.5f, 1, 0.25f, 0.5f); begin(&t, NULL, p, 4, 4); if (i != 5) C(cl, OMSetBlendFactor, f); color(1, 0.5f, 2, 0.25f); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 128); P_HEX(b[i].n, px, 8); REL(p); } drop(&t);
}
static void s_depth(void) {
    static const int fn[] = { 1, 2, 3, 4, 5, 6, 7, 8 }; static const char vs[] = "cbuffer k : register(b0) { float4 c; float z; }; float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, z, 1); }"; Tgt t, z; ID3DBlob *v; int i, k; if (!init() || !target(&t, RGBA8, 4, 4, 1) || !depth(&z, DXGI_FORMAT_D32_FLOAT, 4, 4)) return; v = hlsl(vs, "main", "vs_5_0"); if (!v) return;
    for (i = 0; i < 8; i++) { D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; int r = 0; gfx_desc(&g, rs_, v, ps_, RGBA8); g.DSVFormat = DXGI_FORMAT_D32_FLOAT; g.DepthStencilState.DepthEnable = TRUE; g.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO; g.DepthStencilState.DepthFunc = (D3D12_COMPARISON_FUNC)fn[i]; p = gfx_new(&g); if (!p) continue; for (k = 0; k < 3; k++) { float d = 0.25f + 0.25f * k; clear(&t, 0, 0, 0, 0); C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_DEPTH, 0.5f, 0, 0, NULL); begin(&t, &z, p, 4, 4); color(1, 1, 1, 1); C(cl, SetGraphicsRoot32BitConstants, 0, 1, &d, 4); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 64); r = r * 10 + (px[5] != 0); } P_NUM(nmi("func below equal above", fn[i]), r); REL(p); }
    { D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; float d = 0.125f, e = 1.5f; D3D12_VIEWPORT vp; D3D12_RECT rc; gfx_desc(&g, rs_, v, NULL, DXGI_FORMAT_UNKNOWN); g.DSVFormat = DXGI_FORMAT_D32_FLOAT; g.DepthStencilState.DepthEnable = TRUE; p = gfx_new(&g); if (p) { C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, NULL); C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 0, NULL, FALSE, &z.v); view_set(2, 4); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); C(cl, SetGraphicsRoot32BitConstants, 0, 1, &d, 4); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(z.t, 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, px, 64); P_HEX("depth only", px, 16); C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, NULL); C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 0, NULL, FALSE, &z.v); view_set(4, 4); vp.TopLeftX = vp.TopLeftY = 0; vp.Width = vp.Height = 4; vp.MinDepth = 0.5f; vp.MaxDepth = 0.75f; C(cl, RSSetViewports, 1, &vp); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); d = 0.5f; C(cl, SetGraphicsRoot32BitConstants, 0, 1, &d, 4); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(z.t, 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, px, 64); P_HR("viewport depth range", px[5]);
            C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, NULL); C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 0, NULL, FALSE, &z.v); view_set(4, 4); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); d = -0.5f; C(cl, SetGraphicsRoot32BitConstants, 0, 1, &d, 4); C(cl, DrawInstanced, 3, 1, 0, 0); C(cl, SetGraphicsRoot32BitConstants, 0, 1, &e, 4); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(z.t, 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, px, 64); P_HR("clipped by near far", px[5]); REL(p); rc.left = 1; rc.top = 1; rc.right = 3; rc.bottom = 2; C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_DEPTH, 0.25f, 0, 1, &rc); tex_read(z.t, 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, px, 64); grid("clear rect", 4, 4); } } REL(v); drop(&t); drop(&z);
}
static void s_stencil(void) {
    static const int op[] = { 1, 2, 3, 4, 5, 6, 7, 8 }; Tgt t, z; int i; if (!init() || !target(&t, RGBA8, 4, 4, 1) || !depth(&z, DXGI_FORMAT_D24_UNORM_S8_UINT, 4, 4)) return;
    for (i = 0; i < 8; i++) { D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; unsigned char s[16]; int k; gfx_desc(&g, rs_, vs_, ps_, RGBA8); g.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT; g.DepthStencilState.StencilEnable = TRUE; g.DepthStencilState.FrontFace.StencilPassOp = g.DepthStencilState.BackFace.StencilPassOp = (D3D12_STENCIL_OP)op[i]; p = gfx_new(&g); if (!p) continue; for (k = 0; k < 2; k++) { C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1, (UINT8)(k ? 255 : 0), 0, NULL); begin(&t, &z, p, 4, 4); C(cl, OMSetStencilRef, 0x5a); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(z.t, 1, D3D12_RESOURCE_STATE_DEPTH_WRITE, s, 16); P_NUM(nmi(k ? "op from 255" : "op from 0", op[i]), s[5]); } REL(p); }
    { D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; D3D12_RECT r; r.left = 0; r.top = 0; r.right = 2; r.bottom = 4; gfx_desc(&g, rs_, vs_, ps_, RGBA8); g.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT; g.DepthStencilState.StencilEnable = TRUE; g.DepthStencilState.StencilReadMask = 0x0f; g.DepthStencilState.FrontFace.StencilFunc = g.DepthStencilState.BackFace.StencilFunc = D3D12_COMPARISON_FUNC_EQUAL; p = gfx_new(&g); if (p) { C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_STENCIL, 1, 0x3a, 0, NULL); C(cl, ClearDepthStencilView, z.v, D3D12_CLEAR_FLAG_STENCIL, 1, 0x3b, 1, &r); clear(&t, 0, 0, 0, 0); begin(&t, &z, p, 4, 4); color(1, 1, 1, 1); C(cl, OMSetStencilRef, 0x5a); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 64); grid("masked equal", 4, 1); REL(p); } } drop(&t); drop(&z);
}
static void s_mrt(void) { // bốn đích khác định dạng, chung một dải handle; đích giữa để trống
    static const char ps[] = "struct O { float4 a : SV_Target0; float4 c : SV_Target2; uint4 d : SV_Target3; }; O main() { O o; o.a = float4(1, 0, 0, 1); o.c = float4(0.5, 2, 0, 1); o.d = uint4(9, 0, 0, 0); return o; }"; static const DXGI_FORMAT f[4] = { RGBA8, RGBA8, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32_UINT }; ID3D12Resource *t[4]; ID3D12DescriptorHeap *h; ID3DBlob *b; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; int i; float z[4] = { 0 }; D3D12_CPU_DESCRIPTOR_HANDLE v, w[4]; if (!init()) return; h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4, 0); b = hlsl(ps, "main", "ps_5_0"); if (!h || !b) return; for (i = 0; i < 4; i++) { D3D12_RESOURCE_DESC d = tex_desc(f[i], 4, 4, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); if (!(t[i] = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, RT, NULL))) return; w[i] = cpu_at(h, i); C(dev, CreateRenderTargetView, t[i], NULL, w[i]); C(cl, ClearRenderTargetView, w[i], z, 0, NULL); }
    gfx_desc(&g, rs_, vs_, b, RGBA8); g.NumRenderTargets = 4; for (i = 0; i < 4; i++) g.RTVFormats[i] = f[i]; p = gfx_new(&g); if (!p) return; v = w[0]; C(cl, SetGraphicsRootSignature, rs_); C(cl, SetPipelineState, p); C(cl, OMSetRenderTargets, 4, &v, TRUE, NULL); view_set(4, 4); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); C(cl, DrawInstanced, 3, 1, 0, 0); for (i = 0; i < 4; i++) { tex_read(t[i], 0, RT, px, 64); P_HR(nmi("target", i), px[5]); } REL(p); REL(b); REL(h); for (i = 0; i < 4; i++) REL(t[i]);
}
static void s_msaa(void) { // khử răng cưa: xoá, vẽ, gộp; mặt nạ mẫu
    Tgt m, t; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; if (!init() || !target(&m, DXGI_FORMAT_R16G16B16A16_FLOAT, 4, 4, 4) || !target(&t, DXGI_FORMAT_R16G16B16A16_FLOAT, 4, 4, 1)) return; gfx_desc(&g, rs_, vs_, ps_, DXGI_FORMAT_R16G16B16A16_FLOAT); g.SampleDesc.Count = 4; g.SampleMask = 0x3; p = gfx_new(&g); if (!p) return;
#define RESOLVE() barrier(m.t, RT, D3D12_RESOURCE_STATE_RESOLVE_SOURCE); barrier(t.t, RT, D3D12_RESOURCE_STATE_RESOLVE_DEST); C(cl, ResolveSubresource, t.t, 0, m.t, 0, DXGI_FORMAT_R16G16B16A16_FLOAT); barrier(m.t, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, RT); barrier(t.t, D3D12_RESOURCE_STATE_RESOLVE_DEST, RT); tex_read(t.t, 0, RT, px, 128)
    clear(&m, 1, 0.5f, 0, 1); RESOLVE(); P_HEX("clear", px, 8); clear(&m, 0, 0, 0, 0); begin(&m, NULL, p, 4, 4); color(1, 2, 4, 1); C(cl, DrawInstanced, 3, 1, 0, 0); RESOLVE(); P_HEX("half of samples", px, 8); REL(p); drop(&m); drop(&t);
}
static void s_render_pass(void) {
    ID3D12GraphicsCommandList4 *l = NULL; Tgt t, m; D3D12_RENDER_PASS_RENDER_TARGET_DESC r; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; int i; if (!init() || !target(&t, RGBA8, 4, 4, 1) || !target(&m, RGBA8, 4, 4, 4)) return; if (FAILED(C(cl, QueryInterface, &IID_ID3D12GraphicsCommandList4, (void **)&l))) { P_SKIP("list4"); return; } gfx_desc(&g, rs_, vs_, ps_, RGBA8); p = gfx_new(&g); if (!p) return;
    for (i = 0; i < 3; i++) { memset(&r, 0, sizeof r); r.cpuDescriptor = t.v; r.BeginningAccess.Type = i == 0 ? D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR : D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_PRESERVE; r.BeginningAccess.Clear.ClearValue.Format = RGBA8; r.BeginningAccess.Clear.ClearValue.Color[2] = 1; r.BeginningAccess.Clear.ClearValue.Color[3] = 1; r.EndingAccess.Type = D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_PRESERVE; C(l, BeginRenderPass, 1, &r, NULL, D3D12_RENDER_PASS_FLAG_NONE); if (i) { D3D12_RECT s; C(l, SetGraphicsRootSignature, rs_); C(l, SetPipelineState, p); view_set(4, 4); s.left = i; s.top = 0; s.right = i + 1; s.bottom = 4; C(l, RSSetScissorRects, 1, &s); C(l, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); color(i == 1, i == 2, 0, 1); C(l, DrawInstanced, 3, 1, 0, 0); } C0(l, EndRenderPass); } tex_read(t.t, 0, RT, px, 64); grid("clear then two passes", 4, 2);
    { D3D12_RENDER_PASS_ENDING_ACCESS_RESOLVE_SUBRESOURCE_PARAMETERS q; memset(&q, 0, sizeof q); q.SrcRect.right = q.SrcRect.bottom = 4; memset(&r, 0, sizeof r); r.cpuDescriptor = m.v; r.BeginningAccess.Type = D3D12_RENDER_PASS_BEGINNING_ACCESS_TYPE_CLEAR; r.BeginningAccess.Clear.ClearValue.Format = RGBA8; r.BeginningAccess.Clear.ClearValue.Color[1] = 1; r.EndingAccess.Type = D3D12_RENDER_PASS_ENDING_ACCESS_TYPE_RESOLVE; r.EndingAccess.Resolve.pSrcResource = m.t; r.EndingAccess.Resolve.pDstResource = t.t; r.EndingAccess.Resolve.SubresourceCount = 1; r.EndingAccess.Resolve.pSubresourceParameters = &q; r.EndingAccess.Resolve.Format = RGBA8; r.EndingAccess.Resolve.ResolveMode = D3D12_RESOLVE_MODE_AVERAGE; barrier(t.t, RT, D3D12_RESOURCE_STATE_RESOLVE_DEST); C(l, BeginRenderPass, 1, &r, NULL, D3D12_RENDER_PASS_FLAG_NONE); C0(l, EndRenderPass); barrier(t.t, D3D12_RESOURCE_STATE_RESOLVE_DEST, RT); tex_read(t.t, 0, RT, px, 64); P_HR("resolve at end", px[5]); } C0(l, Release); REL(p); drop(&t); drop(&m);
}
static void s_sample(void) { // lấy mẫu trong pixel shader: điểm, viền, gương, so sánh, mip, sampler tĩnh và sampler trong heap
    static const char ps[] = "Texture2D t : register(t0); SamplerState p : register(s0); SamplerState b : register(s1); SamplerState m : register(s2); SamplerComparisonState c : register(s3); SamplerState l : register(s4);\nfloat4 main(float4 q : SV_Position) : SV_Target { uint x = (uint)q.x; if (x == 0) return t.SampleLevel(p, float2(0.875, 0.125), 0); if (x == 1) return t.SampleLevel(b, float2(1.5, 0.5), 0); if (x == 2) return t.SampleLevel(m, float2(1.125, 0.125), 0); if (x == 3) return t.SampleCmpLevelZero(c, float2(0.125, 0.125), 0.5); if (x == 4) return t.SampleLevel(p, float2(0.1, 0.1), 1); if (x == 5) return t.SampleLevel(l, float2(0.25, 0.25), 0); if (x == 6) return t.SampleLevel(p, float2(-0.125, 0.125), 0); return t.Gather(p, float2(0.5, 0.5)); }";
    D3D12_DESCRIPTOR_RANGE r[2]; D3D12_ROOT_PARAMETER rp[2]; D3D12_STATIC_SAMPLER_DESC s[4]; D3D12_SAMPLER_DESC sd; ID3D12RootSignature *rs; ID3D12DescriptorHeap *h[2]; ID3DBlob *b; ID3D12PipelineState *p; ID3D12Resource *x, *u[2]; Tgt t; D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R32_FLOAT, 4, 4, 1, 2, 0); D3D12_GRAPHICS_PIPELINE_STATE_DESC g; int i; if (!init() || !target(&t, DXGI_FORMAT_R32G32B32A32_FLOAT, 8, 1, 1)) return; r[0] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0); r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 4); rp[0] = rp_table(r, 1); rp[1] = rp_table(r + 1, 1); memset(s, 0, sizeof s);
    for (i = 0; i < 4; i++) { s[i].Filter = i == 3 ? D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_POINT; s[i].AddressU = s[i].AddressV = s[i].AddressW = i == 1 ? D3D12_TEXTURE_ADDRESS_MODE_BORDER : i == 2 ? D3D12_TEXTURE_ADDRESS_MODE_MIRROR : D3D12_TEXTURE_ADDRESS_MODE_WRAP; s[i].ComparisonFunc = i == 3 ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_NEVER; s[i].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE; s[i].MaxLOD = D3D12_FLOAT32_MAX; s[i].ShaderRegister = i; } rs = root_new(rp, 2, s, 4, D3D12_ROOT_SIGNATURE_FLAG_NONE); b = hlsl(ps, "main", "ps_5_0"); h[0] = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, 1); h[1] = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 1, 1); x = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL); if (!rs || !b || !h[0] || !h[1] || !x) return;
    for (i = 0; i < 2; i++) { D3D12_PLACED_SUBRESOURCE_FOOTPRINT f; D3D12_TEXTURE_COPY_LOCATION a, c; UINT64 n = 0; char *m = NULL; UINT k, j; C(dev, GetCopyableFootprints, &d, i, 1, 0, &f, NULL, NULL, &n); u[i] = buf_new(D3D12_HEAP_TYPE_UPLOAD, n, 0); if (!u[i]) return; C(u[i], Map, 0, NULL, (void **)&m); if (!m) return; for (k = 0; k < f.Footprint.Height; k++) for (j = 0; j < f.Footprint.Width; j++) ((float *)(m + k * f.Footprint.RowPitch))[j] = i ? 100.0f + j : (float)(k * 4 + j); memset(&a, 0, sizeof a); memset(&c, 0, sizeof c); a.pResource = x; a.SubresourceIndex = i; c.pResource = u[i]; c.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; c.PlacedFootprint = f; C(cl, CopyTextureRegion, &a, 0, 0, 0, &c, NULL); } barrier(x, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); C(dev, CreateShaderResourceView, x, NULL, cpu_at(h[0], 0)); memset(&sd, 0, sizeof sd); sd.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; sd.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER; sd.MaxLOD = D3D12_FLOAT32_MAX; C(dev, CreateSampler, &sd, cpu_at(h[1], 0));
    gfx_desc(&g, rs, vs_, b, DXGI_FORMAT_R32G32B32A32_FLOAT); p = gfx_new(&g); if (!p) return; C(cl, SetDescriptorHeaps, 2, h); C(cl, SetGraphicsRootSignature, rs); C(cl, SetPipelineState, p); C(cl, SetGraphicsRootDescriptorTable, 0, gpu_at(h[0], 0)); C(cl, SetGraphicsRootDescriptorTable, 1, gpu_at(h[1], 0)); C(cl, OMSetRenderTargets, 1, &t.v, FALSE, NULL); view_set(8, 1); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); C(cl, DrawInstanced, 3, 1, 0, 0); tex_read(t.t, 0, RT, px, 128); { static const char *const n[8] = { "point", "border", "mirror", "compare", "mip 1", "linear heap sampler", "wrap negative", "gather" }; for (i = 0; i < 8; i++) P_HEX(n[i], px + i * 4, 16); } REL(rs); REL(b); REL(p); REL(h[0]); REL(h[1]); REL(x); REL(u[0]); REL(u[1]); drop(&t);
}
static void s_stages(void) { // hình học và chia lưới
    static const char gs[] = "struct V { float4 p : SV_Position; }; [maxvertexcount(4)] void main(point V i[1], uint id : SV_PrimitiveID, inout TriangleStream<V> s) { V o; float x = -1 + id * 1.0; for (uint k = 0; k < 4; k++) { o.p = float4(x + (k & 1) * 0.5, (k & 2) ? -1 : 1, 0, 1); s.Append(o); } }", pvs[] = "struct V { float4 p : SV_Position; }; V main(uint i : SV_VertexID) { V o; o.p = float4(0, 0, 0, 1); return o; }";
    static const char tv[] = "struct V { float3 p : POS; }; V main(uint i : SV_VertexID) { V o; o.p = float3(i & 1 ? 1 : -1, i & 2 ? -1 : 1, 0); return o; }", th[] = "struct V { float3 p : POS; }; struct K { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; }; K pc() { K k; k.e[0] = k.e[1] = k.e[2] = k.e[3] = 2; k.i[0] = k.i[1] = 2; return k; } [domain(\"quad\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(4)] [patchconstantfunc(\"pc\")] V main(InputPatch<V, 4> p, uint i : SV_OutputControlPointID) { return p[i]; }", td[] = "struct V { float3 p : POS; }; struct K { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; }; [domain(\"quad\")] float4 main(K k, float2 u : SV_DomainLocation, const OutputPatch<V, 4> p) : SV_Position { return float4(lerp(lerp(p[0].p, p[1].p, u.x), lerp(p[2].p, p[3].p, u.x), u.y) * 0.5, 1); }";
    Tgt t; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *p; ID3DBlob *a, *b, *v, *h, *d; if (!init() || !target(&t, RGBA8, 8, 8, 1)) return; a = hlsl(gs, "main", "gs_5_0"); b = hlsl(pvs, "main", "vs_5_0"); v = hlsl(tv, "main", "vs_5_0"); h = hlsl(th, "main", "hs_5_0"); d = hlsl(td, "main", "ds_5_0");
    if (a && b) { gfx_desc(&g, rs_, b, ps_, RGBA8); g.GS.pShaderBytecode = C0(a, GetBufferPointer); g.GS.BytecodeLength = C0(a, GetBufferSize); g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT; p = gfx_new(&g); if (p) { clear(&t, 0, 0, 0, 0); begin(&t, NULL, p, 8, 8); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_POINTLIST); color(1, 1, 1, 1); C(cl, DrawInstanced, 2, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); grid("geometry", 8, 2); REL(p); } }
    if (v && h && d) { gfx_desc(&g, rs_, v, ps_, RGBA8); g.HS.pShaderBytecode = C0(h, GetBufferPointer); g.HS.BytecodeLength = C0(h, GetBufferSize); g.DS.pShaderBytecode = C0(d, GetBufferPointer); g.DS.BytecodeLength = C0(d, GetBufferSize); g.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH; p = gfx_new(&g); if (p) { clear(&t, 0, 0, 0, 0); begin(&t, NULL, p, 8, 8); C(cl, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST); color(1, 1, 1, 1); C(cl, DrawInstanced, 4, 1, 0, 0); tex_read(t.t, 0, RT, px, 256); grid("tessellation", 8, 8); REL(p); } } REL(a); REL(b); REL(v); REL(h); REL(d); drop(&t);
}
static void s_target_views(void) { // vẽ vào từng mip, từng lớp, và đích typeless nhìn hai kiểu
    ID3D12Resource *x; ID3D12DescriptorHeap *h; D3D12_RENDER_TARGET_VIEW_DESC v; D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R8G8B8A8_TYPELESS, 8, 8, 3, 2, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); UINT i; float c[4] = { 0, 0, 0, 1 }; if (!init()) return; x = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, RT, NULL); h = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 6, 0); if (!x || !h) return; for (i = 0; i < 6; i++) { memset(&v, 0, sizeof v); v.Format = i & 1 ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : RGBA8; v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY; v.Texture2DArray.MipSlice = i % 2; v.Texture2DArray.FirstArraySlice = i / 2; v.Texture2DArray.ArraySize = 1; C(dev, CreateRenderTargetView, x, &v, cpu_at(h, i)); c[0] = (float)(i & 1); c[1] = (float)(i >> 1 & 1); c[2] = (float)(i >> 2 & 1); C(cl, ClearRenderTargetView, cpu_at(h, i), c, 0, NULL); } for (i = 0; i < 6; i++) { tex_read(x, i, RT, px, 256); P_HR(nmi("subresource", i), px[i & 1 ? 15 : 63]); } REL(x); REL(h);
}
PROBE_MAIN({ "clear", s_clear }, { "draw", s_draw }, { "input", s_input }, { "blend", s_blend }, { "depth", s_depth }, { "stencil", s_stencil }, { "mrt", s_mrt }, { "msaa", s_msaa }, { "render_pass", s_render_pass }, { "sample", s_sample }, { "stages", s_stages }, { "target_views", s_target_views })
