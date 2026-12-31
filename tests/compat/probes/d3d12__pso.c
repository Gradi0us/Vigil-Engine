// d3d12:  pipeline đồ hoạ, tính toán, luồng mô tả, thư viện pipeline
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

static const char hv[] = "struct V { float4 p : SV_Position; float4 c : COLOR0; }; V main(float3 p : POSITION, float4 c : COLOR) { V o; o.p = float4(p, 1); o.c = c; return o; }";
static const char hp[] = "float4 main(float4 p : SV_Position, float4 c : COLOR0) : SV_Target { return c; }";
static const char hp_uv[] = "float4 main(float4 p : SV_Position, float2 t : TEXCOORD5) : SV_Target { return t.xyxy; }";
static const char hp_cb[] = "cbuffer k : register(b3) { float4 c; }; float4 main() : SV_Target { return c; }";
static const char hc[] = "RWByteAddressBuffer o : register(u0); [numthreads(1,1,1)] void main() { o.Store(0, 5); }";
static const D3D12_INPUT_ELEMENT_DESC il[] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 } };
static ID3DBlob *vs_, *ps_; static ID3D12RootSignature *rs_, *rc_;
static int init(void) { D3D12_ROOT_PARAMETER p = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); if (!gpu_init()) return 0; if (!vs_) { vs_ = hlsl(hv, "main", "vs_5_0"); ps_ = hlsl(hp, "main", "ps_5_0"); rs_ = root_new(NULL, 0, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT); rc_ = root_new(&p, 1, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); } return vs_ && ps_ && rs_ && rc_; }
static void base(D3D12_GRAPHICS_PIPELINE_STATE_DESC *d) { gfx_desc(d, rs_, vs_, ps_, DXGI_FORMAT_R8G8B8A8_UNORM); d->InputLayout.pInputElementDescs = il; d->InputLayout.NumElements = 2; }
static void try_gfx(const char *n, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *d) { ID3D12PipelineState *p = (ID3D12PipelineState *)(size_t)1; HRESULT hr = C(dev, CreateGraphicsPipelineState, d, &IID_ID3D12PipelineState, (void **)&p); P_HR(n, hr); if (FAILED(hr)) P_NUM(nm(n, "null"), p == NULL); else REL(p); }
#define T(n, ...) do { D3D12_GRAPHICS_PIPELINE_STATE_DESC d; base(&d); __VA_ARGS__; try_gfx(n, &d); } while (0)
#define CODE(f, b) (f).pShaderBytecode = C0(b, GetBufferPointer); (f).BytecodeLength = C0(b, GetBufferSize)
static void s_graphics(void) {
    ID3D12PipelineState *a = NULL, *b = NULL; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; if (!init()) return;
    T("ok", (void)0); T("no vs", memset(&d.VS, 0, sizeof d.VS)); T("no ps", memset(&d.PS, 0, sizeof d.PS)); T("no ps no target", memset(&d.PS, 0, sizeof d.PS); d.NumRenderTargets = 0; d.RTVFormats[0] = DXGI_FORMAT_UNKNOWN); T("no root", d.pRootSignature = NULL); T("samples 0", d.SampleDesc.Count = 0); T("samples 4", d.SampleDesc.Count = 4); T("samples 3", d.SampleDesc.Count = 3); T("quality 99", d.SampleDesc.Quality = 99); T("sample mask 0", d.SampleMask = 0);
    T("targets 9", d.NumRenderTargets = 9); T("target format unknown", d.RTVFormats[0] = DXGI_FORMAT_UNKNOWN); T("format past count", d.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM); T("target depth format", d.RTVFormats[0] = DXGI_FORMAT_D32_FLOAT); T("target bc1", d.RTVFormats[0] = DXGI_FORMAT_BC1_UNORM); T("target typeless", d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_TYPELESS); T("target uint for float", d.RTVFormats[0] = DXGI_FORMAT_R32_UINT);
    T("dsv d32", d.DSVFormat = DXGI_FORMAT_D32_FLOAT; d.DepthStencilState.DepthEnable = TRUE); T("dsv color", d.DSVFormat = DXGI_FORMAT_R32_FLOAT; d.DepthStencilState.DepthEnable = TRUE); T("depth on no dsv", d.DepthStencilState.DepthEnable = TRUE); T("stencil on d32", d.DSVFormat = DXGI_FORMAT_D32_FLOAT; d.DepthStencilState.StencilEnable = TRUE);
    T("topology 0", d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED); T("topology patch no hs", d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH); T("topology 9", d.PrimitiveTopologyType = (D3D12_PRIMITIVE_TOPOLOGY_TYPE)9); T("topology point", d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT); T("fill 0", d.RasterizerState.FillMode = (D3D12_FILL_MODE)0); T("cull 0", d.RasterizerState.CullMode = (D3D12_CULL_MODE)0); T("wireframe", d.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME); T("strip cut", d.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF); T("strip cut 9", d.IBStripCutValue = (D3D12_INDEX_BUFFER_STRIP_CUT_VALUE)9);
    T("blend zero factors", d.BlendState.RenderTarget[0].BlendEnable = TRUE; d.BlendState.RenderTarget[0].SrcBlend = (D3D12_BLEND)0); T("blend off zero factors", memset(&d.BlendState, 0, sizeof d.BlendState)); T("alpha blend with color factor", d.BlendState.RenderTarget[0].BlendEnable = TRUE; d.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_SRC_COLOR); T("logic and blend", d.BlendState.RenderTarget[0].BlendEnable = TRUE; d.BlendState.RenderTarget[0].LogicOpEnable = TRUE); T("write mask 0x1f", d.BlendState.RenderTarget[0].RenderTargetWriteMask = 0x1f); T("depth func 0", d.DSVFormat = DXGI_FORMAT_D32_FLOAT; d.DepthStencilState.DepthEnable = TRUE; d.DepthStencilState.DepthFunc = (D3D12_COMPARISON_FUNC)0);
    T("node 2", d.NodeMask = 2); T("flags 0x80", d.Flags = (D3D12_PIPELINE_STATE_FLAGS)0x80); T("depth bias", d.RasterizerState.DepthBias = 10; d.RasterizerState.SlopeScaledDepthBias = 1.5f; d.RasterizerState.DepthBiasClamp = 0.01f);
    base(&g); a = gfx_new(&g); b = gfx_new(&g); if (a && b) { ID3D12Device *v = NULL; P_NUM("same desc same object", a == b); P_NUM("refs", refs(a)); C(a, GetDevice, &IID_ID3D12Device, (void **)&v); P_NUM("device", v == dev); REL(v); } P_HR("test only", C(dev, CreateGraphicsPipelineState, &g, &IID_ID3D12PipelineState, NULL)); REL(a); REL(b);
}
static void s_shaders(void) { // khớp nối giữa các tầng
    ID3DBlob *uv, *cb, *cs, *junk, *v1, *p1; D3D12_INPUT_ELEMENT_DESC e[3]; if (!init()) return; uv = hlsl(hp_uv, "main", "ps_5_0"); cb = hlsl(hp_cb, "main", "ps_5_0"); cs = hlsl(hc, "main", "cs_5_0"); v1 = hlsl(hv, "main", "vs_5_1"); p1 = hlsl(hp, "main", "ps_5_1"); junk = hlsl(hp, "main", "ps_5_0"); if (!uv || !cb || !cs || !v1 || !p1 || !junk) return; memcpy(e, il, sizeof il); e[2] = il[1];
    T("profile 5_1", CODE(d.VS, v1); CODE(d.PS, p1)); T("5_0 with 5_1", CODE(d.PS, p1)); T("ps input not written", CODE(d.PS, uv)); T("root lacks cbv", CODE(d.PS, cb)); T("cs as vs", CODE(d.VS, cs)); T("vs as ps", CODE(d.PS, vs_)); T("ps as vs", CODE(d.VS, ps_)); T("no layout", d.InputLayout.NumElements = 0); T("layout lacks color", d.InputLayout.NumElements = 1); e[0].SemanticName = "position"; e[1].SemanticName = "Color"; T("lower case names", d.InputLayout.pInputElementDescs = e); e[0] = il[0]; e[1] = il[1]; e[1].SemanticName = "COLOR0"; T("name with digit", d.InputLayout.pInputElementDescs = e); e[1] = il[1]; T("duplicate element", d.InputLayout.pInputElementDescs = e; d.InputLayout.NumElements = 3); e[2].SemanticName = "EXTRA"; T("extra element", d.InputLayout.pInputElementDescs = e; d.InputLayout.NumElements = 3); e[1].SemanticIndex = 1; T("wrong index", d.InputLayout.pInputElementDescs = e); e[1] = il[1]; e[1].InputSlot = 32; T("slot 32", d.InputLayout.pInputElementDescs = e); e[1] = il[1]; e[1].AlignedByteOffset = 2; T("offset 2", d.InputLayout.pInputElementDescs = e); e[1] = il[1]; e[1].Format = DXGI_FORMAT_R8G8B8A8_UINT; T("uint for float", d.InputLayout.pInputElementDescs = e); e[1] = il[1]; e[1].InstanceDataStepRate = 1; T("step on vertex data", d.InputLayout.pInputElementDescs = e); e[1] = il[1]; e[1].Format = DXGI_FORMAT_BC1_UNORM; T("bc1 element", d.InputLayout.pInputElementDescs = e); e[1] = il[1];
    { ID3D12RootSignature *deny = root_new(NULL, 0, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); T("root without layout flag", d.pRootSignature = deny); REL(deny); } { unsigned char *q = (unsigned char *)C0(junk, GetBufferPointer); T("truncated", CODE(d.PS, junk); d.PS.BytecodeLength -= 8); T("length 0 with pointer", CODE(d.PS, junk); d.PS.BytecodeLength = 0); q[6] ^= 0xff; T("bad checksum", CODE(d.PS, junk)); memset(q, 0, 4); T("bad magic", CODE(d.PS, junk)); } REL(uv); REL(cb); REL(cs); REL(v1); REL(p1); REL(junk);
}
static void s_compute(void) {
    ID3DBlob *cs, *c1; D3D12_COMPUTE_PIPELINE_STATE_DESC d; ID3D12PipelineState *p = NULL; if (!init()) return; cs = hlsl(hc, "main", "cs_5_0"); c1 = hlsl(hc, "main", "cs_5_1"); if (!cs || !c1) return; memset(&d, 0, sizeof d); d.pRootSignature = rc_; CODE(d.CS, cs);
#define TC(n) do { REL(p); P_HR(n, C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&p)); } while (0)
    TC("ok"); CODE(d.CS, c1); TC("cs_5_1"); d.pRootSignature = NULL; TC("no root"); d.pRootSignature = rs_; TC("root lacks uav"); d.pRootSignature = rc_; CODE(d.CS, ps_); TC("ps as cs"); memset(&d.CS, 0, sizeof d.CS); TC("no code"); CODE(d.CS, cs); d.NodeMask = 2; TC("node 2"); d.NodeMask = 0; d.Flags = (D3D12_PIPELINE_STATE_FLAGS)0x80; TC("flags 0x80"); d.Flags = D3D12_PIPELINE_STATE_FLAG_NONE; TC("ok again"); P_HR("test only", C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, NULL));
    REL(p); REL(cs); REL(c1);
}
static void s_cached(void) {
    ID3DBlob *cs, *b = NULL; D3D12_COMPUTE_PIPELINE_STATE_DESC d; ID3D12PipelineState *p = NULL, *q = NULL; unsigned char junk[256]; if (!init()) return; cs = hlsl(hc, "main", "cs_5_0"); if (!cs) return; memset(&d, 0, sizeof d); memset(junk, 0x33, sizeof junk); d.pRootSignature = rc_; CODE(d.CS, cs); C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&p); if (!p) return;
    P_HR("get", C(p, GetCachedBlob, &b)); if (b) { P_NUM("size > 0", C0(b, GetBufferSize) > 0); d.CachedPSO.pCachedBlob = C0(b, GetBufferPointer); d.CachedPSO.CachedBlobSizeInBytes = C0(b, GetBufferSize); P_HR("reuse", C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&q)); REL(q); d.CachedPSO.pCachedBlob = junk; d.CachedPSO.CachedBlobSizeInBytes = sizeof junk; P_NUM("junk blob fails", FAILED(C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&q))); REL(q); d.CachedPSO.CachedBlobSizeInBytes = 0; P_HR("junk size 0", C(dev, CreateComputePipelineState, &d, &IID_ID3D12PipelineState, (void **)&q)); REL(q); REL(b); } REL(p); REL(cs);
}
// Luồng mô tả pipeline (ID3D12Device2): Unreal và Unity tạo mọi PSO bằng cách này.
typedef struct { unsigned char *p; size_t n; } Str; static UINT64 room[256];
static void put(Str *s, UINT type, const void *v, size_t size, size_t al) { size_t at = s->n; memcpy(s->p + at, &type, 4); at = (at + 4 + al - 1) & ~(al - 1); memcpy(s->p + at, v, size); s->n = (at + size + sizeof(void *) - 1) & ~(sizeof(void *) - 1); }
static HRESULT stream(ID3D12Device2 *d, const char *n, Str *s) { D3D12_PIPELINE_STATE_STREAM_DESC q; ID3D12PipelineState *p = NULL; HRESULT hr; q.SizeInBytes = s->n; q.pPipelineStateSubobjectStream = s->p; hr = C(d, CreatePipelineState, &q, &IID_ID3D12PipelineState, (void **)&p); P_HR(n, hr); REL(p); s->n = 0; return hr; }
#define PTR sizeof(void *)
static void s_stream(void) {
    ID3D12Device2 *d = NULL; Str s; ID3DBlob *cs; D3D12_SHADER_BYTECODE v, p, c; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; struct D3D12_RT_FORMAT_ARRAY rt; D3D12_INPUT_LAYOUT_DESC l; UINT x; if (!init()) return; if (FAILED(C(dev, QueryInterface, &IID_ID3D12Device2, (void **)&d))) { P_SKIP("device2"); return; } cs = hlsl(hc, "main", "cs_5_0"); if (!cs) return; s.p = (unsigned char *)room; s.n = 0; memset(room, 0, sizeof room); CODE(v, vs_); CODE(p, ps_); CODE(c, cs); base(&g); memset(&rt, 0, sizeof rt); rt.NumRenderTargets = 1; rt.RTFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; l = g.InputLayout;
#define ROOT(r) put(&s, 0, &(r), PTR, PTR)
    ROOT(rc_); put(&s, 6, &c, sizeof c, PTR); stream(d, "compute", &s); put(&s, 6, &c, sizeof c, PTR); stream(d, "compute no root", &s); put(&s, 6, &c, sizeof c, PTR); ROOT(rc_); stream(d, "compute reversed", &s); ROOT(rc_); put(&s, 6, &c, sizeof c, PTR); put(&s, 6, &c, sizeof c, PTR); stream(d, "duplicate cs", &s); ROOT(rs_); put(&s, 1, &v, sizeof v, PTR); put(&s, 6, &c, sizeof c, PTR); stream(d, "vs and cs", &s); ROOT(rc_); stream(d, "root only", &s); stream(d, "empty", &s);
    ROOT(rs_); put(&s, 12, &l, sizeof l, PTR); x = 3; put(&s, 14, &x, 4, 4); put(&s, 1, &v, sizeof v, PTR); put(&s, 2, &p, sizeof p, PTR); put(&s, 15, &rt, sizeof rt, 4); stream(d, "graphics minimal", &s);
    ROOT(rs_); put(&s, 12, &l, sizeof l, PTR); put(&s, 14, &x, 4, 4); put(&s, 1, &v, sizeof v, PTR); put(&s, 2, &p, sizeof p, PTR); put(&s, 15, &rt, sizeof rt, 4); put(&s, 8, &g.BlendState, sizeof g.BlendState, 4); put(&s, 9, &g.SampleMask, 4, 4); put(&s, 10, &g.RasterizerState, sizeof g.RasterizerState, 4); put(&s, 11, &g.DepthStencilState, sizeof g.DepthStencilState, 4); put(&s, 17, &g.SampleDesc, 8, 4); stream(d, "graphics full", &s);
    { UINT ds[14]; memset(ds, 0, sizeof ds); memcpy(ds, &g.DepthStencilState, sizeof g.DepthStencilState); ROOT(rs_); put(&s, 12, &l, sizeof l, PTR); put(&s, 14, &x, 4, 4); put(&s, 1, &v, sizeof v, PTR); put(&s, 2, &p, sizeof p, PTR); put(&s, 15, &rt, sizeof rt, 4); put(&s, 21, ds, 56, 4); stream(d, "depth stencil 1", &s); }
    ROOT(rs_); put(&s, 12, &l, sizeof l, PTR); put(&s, 1, &v, sizeof v, PTR); put(&s, 2, &p, sizeof p, PTR); put(&s, 15, &rt, sizeof rt, 4); stream(d, "graphics no topology", &s); ROOT(rs_); put(&s, 12, &l, sizeof l, PTR); put(&s, 14, &x, 4, 4); put(&s, 1, &v, sizeof v, PTR); put(&s, 2, &p, sizeof p, PTR); stream(d, "ps without target formats", &s); ROOT(rs_); put(&s, 2, &p, sizeof p, PTR); stream(d, "ps only", &s); x = 0; put(&s, 77, &x, 4, 4); stream(d, "type 77", &s); ROOT(rc_); put(&s, 6, &c, sizeof c, PTR); s.n -= PTR; stream(d, "cut short", &s); REL(cs); C0(d, Release);
}
static void s_library(void) {
    ID3D12Device1 *d = NULL; ID3D12PipelineLibrary *l = NULL, *m = NULL; ID3DBlob *cs; D3D12_COMPUTE_PIPELINE_STATE_DESC c; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; ID3D12PipelineState *a = NULL, *b, *q = NULL; void *save = NULL; SIZE_T n; if (!init()) return; if (FAILED(C(dev, QueryInterface, &IID_ID3D12Device1, (void **)&d))) { P_SKIP("device1"); return; } cs = hlsl(hc, "main", "cs_5_0"); if (!cs) return; memset(&c, 0, sizeof c); c.pRootSignature = rc_; CODE(c.CS, cs); base(&g); C(dev, CreateComputePipelineState, &c, &IID_ID3D12PipelineState, (void **)&a); b = gfx_new(&g); if (!a || !b) return;
    P_HR("create", C(d, CreatePipelineLibrary, NULL, 0, &IID_ID3D12PipelineLibrary, (void **)&l)); if (!l) return; P_NUM("empty size > 0", C0(l, GetSerializedSize) > 0); P_HR("load missing", C(l, LoadComputePipeline, L"cs", &c, &IID_ID3D12PipelineState, (void **)&q)); REL(q); P_HR("store", C(l, StorePipeline, L"cs", a)); P_HR("store again", C(l, StorePipeline, L"cs", a)); P_HR("store other name", C(l, StorePipeline, L"cs2", a)); P_HR("store graphics", C(l, StorePipeline, L"gfx", b));
    P_HR("load", C(l, LoadComputePipeline, L"cs", &c, &IID_ID3D12PipelineState, (void **)&q)); P_NUM("load same object", q == a); REL(q); P_HR("load graphics", C(l, LoadGraphicsPipeline, L"gfx", &g, &IID_ID3D12PipelineState, (void **)&q)); REL(q); P_HR("load wrong kind", C(l, LoadComputePipeline, L"gfx", &c, &IID_ID3D12PipelineState, (void **)&q)); REL(q); P_HR("load wrong case", C(l, LoadComputePipeline, L"CS", &c, &IID_ID3D12PipelineState, (void **)&q)); REL(q); g.RasterizerState.CullMode = D3D12_CULL_MODE_BACK; P_HR("load other desc", C(l, LoadGraphicsPipeline, L"gfx", &g, &IID_ID3D12PipelineState, (void **)&q)); REL(q); g.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    n = C0(l, GetSerializedSize); save = malloc(n + 16); P_HR("serialize small", C(l, Serialize, save, n - 1)); P_HR("serialize", C(l, Serialize, save, n)); P_HR("reopen", C(d, CreatePipelineLibrary, save, n, &IID_ID3D12PipelineLibrary, (void **)&m)); if (m) { P_HR("reopened load", C(m, LoadComputePipeline, L"cs", &c, &IID_ID3D12PipelineState, (void **)&q)); REL(q); P_HR("reopened graphics", C(m, LoadGraphicsPipeline, L"gfx", &g, &IID_ID3D12PipelineState, (void **)&q)); REL(q); P_HR("reopened store same", C(m, StorePipeline, L"cs", a)); P_NUM("size kept", C0(m, GetSerializedSize) > 0); REL(m); }
    memset(save, 0x42, n); P_NUM("junk fails", FAILED(C(d, CreatePipelineLibrary, save, n, &IID_ID3D12PipelineLibrary, (void **)&m))); REL(m); P_NUM("short fails", FAILED(C(d, CreatePipelineLibrary, save, 3, &IID_ID3D12PipelineLibrary, (void **)&m))); REL(m); REL(l); REL(a); REL(b); REL(cs); C0(d, Release); /* save để lại: thư viện có thể còn trỏ vào */
}
PROBE_MAIN({ "graphics", s_graphics }, { "shaders", s_shaders }, { "compute", s_compute }, { "cached", s_cached }, { "stream", s_stream }, { "library", s_library })
