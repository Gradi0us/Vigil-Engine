// d3d12:  descriptor heap, view, chép descriptor, đọc lại bằng compute shader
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

static void s_heaps(void) {
    static const struct { const char *n; int t; UINT c, f, node; } t[] = { { "view", 0, 16, 0, 0 }, { "view visible", 0, 16, 1, 0 }, { "sampler", 1, 16, 0, 0 }, { "sampler visible", 1, 2048, 1, 0 }, { "sampler visible 2049", 1, 2049, 1, 0 }, { "rtv", 2, 8, 0, 0 }, { "rtv visible", 2, 8, 1, 0 }, { "dsv", 3, 8, 0, 0 }, { "dsv visible", 3, 8, 1, 0 }, { "zero", 0, 0, 0, 0 }, { "type 9", 9, 4, 0, 0 }, { "flag 8", 0, 4, 8, 0 }, { "node 2", 0, 4, 0, 2 }, { "big visible", 0, 1000000, 1, 0 } };
    int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(t); i++) { D3D12_DESCRIPTOR_HEAP_DESC d, o; ID3D12DescriptorHeap *h = NULL; d.Type = (D3D12_DESCRIPTOR_HEAP_TYPE)t[i].t; d.NumDescriptors = t[i].c; d.Flags = (D3D12_DESCRIPTOR_HEAP_FLAGS)t[i].f; d.NodeMask = t[i].node; P_HR(t[i].n, C(dev, CreateDescriptorHeap, &d, &IID_ID3D12DescriptorHeap, (void **)&h)); if (!h) continue;
        ((void *(STDMETHODCALLTYPE *)(ID3D12DescriptorHeap *, D3D12_DESCRIPTOR_HEAP_DESC *))h->lpVtbl->GetDesc)(h, &o); printf("%s desc = %d %u %u %u\n", t[i].n, (int)o.Type, o.NumDescriptors, (UINT)o.Flags, o.NodeMask); P_NUM(nm(t[i].n, "cpu set"), cpu_at(h, 0).ptr != 0); if (t[i].f & 1) P_NUM(nm(t[i].n, "gpu set"), gpu_at(h, 0).ptr != 0); C0(h, Release); }
}
// Bộ đọc: shader chép 8 giá trị đầu mà nó thấy qua bảng descriptor ra UAV gốc.
static ID3D12Resource *out_; static ID3D12RootSignature *rs_; static UINT got[64];
static int reader_init(const D3D12_DESCRIPTOR_RANGE *r, UINT n) { D3D12_ROOT_PARAMETER p[3]; p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 7); p[1] = rp_table(r, n); p[2] = rp_const(7, 4); REL(rs_); rs_ = root_new(p, 3, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); if (!out_) out_ = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); return rs_ && out_; }
static void reader_set(ID3D12PipelineState *ps, ID3D12DescriptorHeap *h, UINT at) { C(cl, SetDescriptorHeaps, 1, &h); C(cl, SetComputeRootSignature, rs_); C(cl, SetPipelineState, ps); C(cl, SetComputeRootUnorderedAccessView, 0, C0(out_, GetGPUVirtualAddress)); C(cl, SetComputeRootDescriptorTable, 1, gpu_at(h, at)); }
static void reader_run(ID3D12PipelineState *ps, ID3D12DescriptorHeap *h, UINT at) { reader_set(ps, h, at); C(cl, Dispatch, 1, 1, 1); buf_read(out_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, got, sizeof got); }
static void show(const char *n, int c) { int i; printf("%s :", n); for (i = 0; i < c; i++) printf(" %x", got[i]); printf("\n"); }
static void srv_buf(ID3D12Resource *r, UINT fmt, UINT64 first, UINT n, UINT stride, UINT flags, D3D12_CPU_DESCRIPTOR_HANDLE h) { D3D12_SHADER_RESOURCE_VIEW_DESC d; memset(&d, 0, sizeof d); d.Format = (DXGI_FORMAT)fmt; d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER; d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; d.Buffer.FirstElement = first; d.Buffer.NumElements = n; d.Buffer.StructureByteStride = stride; d.Buffer.Flags = (D3D12_BUFFER_SRV_FLAGS)flags; C(dev, CreateShaderResourceView, r, &d, h); }
static void s_copy(void) {
    D3D12_DESCRIPTOR_RANGE r = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 0); ID3D12DescriptorHeap *v, *c, *c2; ID3D12Resource *b; ID3D12PipelineState *ps; UINT data[32], i, sz[2] = { 3, 5 }, dz[3] = { 2, 2, 4 }; D3D12_CPU_DESCRIPTOR_HANDLE s[3], d[3]; if (!gpu_init() || !reader_init(&r, 1)) return; for (i = 0; i < 32; i++) data[i] = 0x100 + i;
    b = upload_new(data, sizeof data); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 32, 1); c = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 32, 0); c2 = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 32, 0); ps = cs_new(rs_, "RWByteAddressBuffer o : register(u7); StructuredBuffer<uint> t[8] : register(t0); [numthreads(1,1,1)] void main() { [unroll] for (uint i = 0; i < 8; i++) o.Store(i * 4, t[i][0]); }", "cs_5_1"); if (!b || !v || !c || !c2 || !ps) return;
    for (i = 0; i < 32; i++) srv_buf(b, 0, i, 1, 4, 0, cpu_at(c, i)); C(dev, CopyDescriptorsSimple, 8, cpu_at(v, 0), cpu_at(c, 4), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); reader_run(ps, v, 0); show("simple", 8);
    s[0] = cpu_at(c, 16); s[1] = cpu_at(c, 24); d[0] = cpu_at(v, 8); d[1] = cpu_at(v, 10); d[2] = cpu_at(v, 12); C(dev, CopyDescriptors, 3, d, dz, 2, s, sz, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); reader_run(ps, v, 8); show("ranges", 8);
    for (i = 0; i < 3; i++) { s[i] = cpu_at(c, 30 - i); d[i] = cpu_at(v, 16 + i); } C(dev, CopyDescriptorsSimple, 8, cpu_at(v, 16), cpu_at(c, 0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); C(dev, CopyDescriptors, 3, d, NULL, 3, s, NULL, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); reader_run(ps, v, 16); show("null sizes", 8);
    C(dev, CopyDescriptorsSimple, 32, cpu_at(c2, 0), cpu_at(c, 0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); for (i = 0; i < 32; i++) srv_buf(b, 0, 0, 1, 4, 0, cpu_at(c, i)); C(dev, CopyDescriptorsSimple, 8, cpu_at(v, 0), cpu_at(c2, 20), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); reader_run(ps, v, 0); show("through second heap", 8); C(dev, CopyDescriptorsSimple, 0, cpu_at(v, 0), cpu_at(c, 0), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); reader_run(ps, v, 0); show("copy of 0", 8);
    /* bảng lệch, đổi bảng giữa hai lệnh, và ghi descriptor sau khi ghi lệnh (root signature 1.0: descriptor được phép đổi tới lúc nộp) */ for (i = 0; i < 16; i++) srv_buf(b, 0, i, 1, 4, 0, cpu_at(v, i)); reader_run(ps, v, 5); show("table offset 5", 8); reader_set(ps, v, 0); for (i = 0; i < 8; i++) srv_buf(b, 0, 31 - i, 1, 4, 0, cpu_at(v, i)); C(cl, Dispatch, 1, 1, 1); buf_read(out_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, got, sizeof got); show("written after set", 8);
    reader_set(ps, v, 8); C(cl, Dispatch, 1, 1, 1); for (i = 8; i < 16; i++) srv_buf(b, 0, 2, 1, 4, 0, cpu_at(v, i)); buf_read(out_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, got, sizeof got); show("written after dispatch", 8); REL(b); REL(v); REL(c); REL(c2); REL(ps);
}
static void s_buffers(void) { // các kiểu nhìn buffer: có định dạng, thô, cấu trúc; ra ngoài biên đọc 0
    D3D12_DESCRIPTOR_RANGE r[2]; ID3D12DescriptorHeap *v; ID3D12Resource *b; ID3D12PipelineState *ps; UINT data[32], i; D3D12_CONSTANT_BUFFER_VIEW_DESC cb; if (!gpu_init()) return; r[0] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0); r[1] = dr(D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0); if (!reader_init(r, 2)) return; for (i = 0; i < 32; i++) data[i] = 0x01020304u * (i + 1); b = buf_new(D3D12_HEAP_TYPE_UPLOAD, 512, 0); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, 1); if (!b || !v) return; { char *m = NULL; C(b, Map, 0, NULL, (void **)&m); if (!m) return; memcpy(m, data, sizeof data); memcpy(m + 256, data + 8, 96); }
    ps = cs_new(rs_, "RWByteAddressBuffer o : register(u7); Buffer<uint4> a : register(t0); ByteAddressBuffer b : register(t1); struct S { uint x; uint3 y; }; StructuredBuffer<S> c : register(t2); Buffer<float4> d : register(t3); cbuffer k : register(b0) { uint4 q[2]; };\n[numthreads(1,1,1)] void main() { o.Store4(0, a[1]); o.Store2(16, b.Load2(4)); S s = c[1]; o.Store(24, s.x); o.Store3(28, s.y); o.Store4(40, asuint(d[0])); o.Store4(56, a[100]); o.Store(72, b.Load(4000)); o.Store(76, c[100].x); o.Store2(80, q[1].xy); uint n, z; a.GetDimensions(n); o.Store(88, n); b.GetDimensions(n); o.Store(92, n); c.GetDimensions(n, z); o.Store2(96, uint2(n, z)); }", "cs_5_0"); if (!ps) return;
    srv_buf(b, DXGI_FORMAT_R8G8B8A8_UINT, 2, 5, 0, 0, cpu_at(v, 0)); srv_buf(b, DXGI_FORMAT_R32_TYPELESS, 4, 12, 0, D3D12_BUFFER_SRV_FLAG_RAW, cpu_at(v, 1)); srv_buf(b, 0, 1, 4, 16, 0, cpu_at(v, 2)); srv_buf(b, DXGI_FORMAT_R32_FLOAT, 3, 2, 0, 0, cpu_at(v, 3)); cb.BufferLocation = C0(b, GetGPUVirtualAddress) + 256; cb.SizeInBytes = 256; C(dev, CreateConstantBufferView, &cb, cpu_at(v, 4)); reader_run(ps, v, 0); show("typed", 4); memmove(got, got + 4, sizeof got - 16); show("raw struct float oob dims", 22);
    srv_buf(NULL, DXGI_FORMAT_R8G8B8A8_UINT, 0, 5, 0, 0, cpu_at(v, 0)); srv_buf(NULL, DXGI_FORMAT_R32_TYPELESS, 0, 12, 0, D3D12_BUFFER_SRV_FLAG_RAW, cpu_at(v, 1)); srv_buf(NULL, 0, 0, 4, 16, 0, cpu_at(v, 2)); srv_buf(NULL, DXGI_FORMAT_R32_FLOAT, 0, 2, 0, 0, cpu_at(v, 3)); C(dev, CreateConstantBufferView, NULL, cpu_at(v, 4)); reader_run(ps, v, 0); show("null views", 22); P_HR("removed", C0(dev, GetDeviceRemovedReason)); REL(b); REL(v); REL(ps);
}
static void s_textures(void) { // view theo mip, lớp, đổi kênh, sRGB, ResourceMinLODClamp, và view trống
    D3D12_DESCRIPTOR_RANGE r = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 6, 0); ID3D12DescriptorHeap *v; ID3D12Resource *t, *u; ID3D12PipelineState *ps; D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R8G8B8A8_TYPELESS, 4, 4, 2, 2, 0); D3D12_PLACED_SUBRESOURCE_FOOTPRINT f[4]; UINT64 total = 0; D3D12_SHADER_RESOURCE_VIEW_DESC s; char *m = NULL; UINT i, x, y; if (!gpu_init() || !reader_init(&r, 1)) return; C(dev, GetCopyableFootprints, &d, 0, 4, 0, f, NULL, NULL, &total); t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_COPY_DEST, NULL); u = buf_new(D3D12_HEAP_TYPE_UPLOAD, total, 0); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8, 1); if (!t || !u || !v) return; C(u, Map, 0, NULL, (void **)&m); if (!m) return;
    for (i = 0; i < 4; i++) { D3D12_TEXTURE_COPY_LOCATION a, b; for (y = 0; y < f[i].Footprint.Height; y++) for (x = 0; x < f[i].Footprint.Width; x++) { unsigned char *p = (unsigned char *)m + f[i].Offset + y * f[i].Footprint.RowPitch + x * 4; p[0] = (unsigned char)(i * 64 + 1); p[1] = (unsigned char)x; p[2] = (unsigned char)y; p[3] = 255; } memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); a.pResource = t; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; a.SubresourceIndex = i; b.pResource = u; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint = f[i]; C(cl, CopyTextureRegion, &a, 0, 0, 0, &b, NULL); } barrier(t, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE); P_HR("upload", gpu_run());
    ps = cs_new(rs_, "RWByteAddressBuffer o : register(u7); Texture2D<uint4> a : register(t0); Texture2DArray<uint4> b : register(t1); Texture2D<uint4> c : register(t2); Texture2D<float4> d : register(t3); Texture2D<float4> e : register(t4); Texture2D<uint4> g : register(t5);\nuint pk(uint4 v) { return v.x | v.y << 8 | v.z << 16 | v.w << 24; } [numthreads(1,1,1)] void main() { o.Store(0, pk(a.Load(int3(3, 2, 0)))); o.Store(4, pk(a.Load(int3(1, 1, 1)))); o.Store(8, pk(b.Load(int4(2, 1, 0, 0)))); o.Store(12, pk(c.Load(int3(3, 1, 0)))); o.Store4(16, asuint(d.Load(int3(0, 0, 0)))); o.Store4(32, asuint(e.Load(int3(0, 0, 0)))); o.Store(48, pk(a.Load(int3(9, 9, 0)))); o.Store(52, pk(a.Load(int3(0, 0, 5)))); uint w, h, n, l; a.GetDimensions(0, w, h, n); o.Store3(56, uint3(w, h, n)); b.GetDimensions(0, w, h, l, n); o.Store4(68, uint4(w, h, l, n)); g.GetDimensions(0, w, h, n); o.Store3(84, uint3(w, h, n)); }", "cs_5_0"); if (!ps) return;
    memset(&s, 0, sizeof s); s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Format = DXGI_FORMAT_R8G8B8A8_UINT; s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; s.Texture2D.MipLevels = (UINT)-1; C(dev, CreateShaderResourceView, t, &s, cpu_at(v, 0)); s.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(2, 1, 4, 5); C(dev, CreateShaderResourceView, t, &s, cpu_at(v, 2)); s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Texture2D.MostDetailedMip = 1; s.Texture2D.MipLevels = 1; C(dev, CreateShaderResourceView, t, &s, cpu_at(v, 5)); s.Texture2D.MostDetailedMip = 0; s.Format = DXGI_FORMAT_R8G8B8A8_UNORM; s.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(3, 4, 5, 1); C(dev, CreateShaderResourceView, t, &s, cpu_at(v, 3)); s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; C(dev, CreateShaderResourceView, NULL, &s, cpu_at(v, 4)); memset(&s, 0, sizeof s); s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Format = DXGI_FORMAT_R8G8B8A8_UINT; s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; s.Texture2DArray.MipLevels = 2; s.Texture2DArray.FirstArraySlice = 1; s.Texture2DArray.ArraySize = 1; C(dev, CreateShaderResourceView, t, &s, cpu_at(v, 1));
    reader_run(ps, v, 0); show("loads", 4); memmove(got, got + 4, sizeof got - 16); show("swizzle and null", 8); memmove(got, got + 8, sizeof got - 32); show("oob then sizes", 12); P_HR("removed", C0(dev, GetDeviceRemovedReason)); REL(t); REL(u); REL(v); REL(ps);
}
static void s_two_tables(void) { // cs_5_1: mảng không giới hạn, chỉ số động, nhiều space
    D3D12_DESCRIPTOR_RANGE r = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 0); ID3D12DescriptorHeap *v; ID3D12Resource *b; ID3D12PipelineState *ps; UINT data[64], i; if (!gpu_init()) return; r.RegisterSpace = 3; if (!reader_init(&r, 1)) return; for (i = 0; i < 64; i++) data[i] = i * i; b = upload_new(data, sizeof data); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, 1); if (!b || !v) return; for (i = 0; i < 64; i++) srv_buf(b, 0, i, 1, 4, 0, cpu_at(v, i));
    ps = cs_new(rs_, "RWByteAddressBuffer o : register(u7); cbuffer k : register(b7) { uint4 q; }; StructuredBuffer<uint> t[] : register(t0, space3); [numthreads(8,1,1)] void main(uint3 id : SV_DispatchThreadID) { uint i = q.x + id.x * q.y; o.Store(id.x * 4, t[NonUniformResourceIndex(i)][0]); }", "cs_5_1"); if (!ps) return; reader_set(ps, v, 10); C(cl, SetComputeRoot32BitConstant, 2, 3, 0); C(cl, SetComputeRoot32BitConstant, 2, 5, 1); C(cl, Dispatch, 1, 1, 1); buf_read(out_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, got, sizeof got); show("bindless", 8); REL(b); REL(v); REL(ps);
}
static void s_counter(void) { // UAV có bộ đếm: Append, IncrementCounter
    D3D12_DESCRIPTOR_RANGE r = dr(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0); ID3D12DescriptorHeap *v; ID3D12Resource *b, *c; ID3D12PipelineState *ps, *p2; D3D12_UNORDERED_ACCESS_VIEW_DESC d; UINT o[32], i, sum = 0; if (!gpu_init() || !reader_init(&r, 1)) return; b = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); c = buf_new(D3D12_HEAP_TYPE_DEFAULT, 8192, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, 1); if (!b || !c || !v) return; memset(&d, 0, sizeof d); d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; d.Buffer.NumElements = 32; d.Buffer.StructureByteStride = 4; d.Buffer.CounterOffsetInBytes = 4096; C(dev, CreateUnorderedAccessView, b, c, &d, cpu_at(v, 0));
    ps = cs_new(rs_, "AppendStructuredBuffer<uint> a : register(u0); [numthreads(10,1,1)] void main(uint3 id : SV_DispatchThreadID) { a.Append(id.x + 1); }", "cs_5_0"); p2 = cs_new(rs_, "RWStructuredBuffer<uint> a : register(u0); RWByteAddressBuffer o : register(u7); [numthreads(1,1,1)] void main() { o.Store(0, a.IncrementCounter()); o.Store(4, a.IncrementCounter()); o.Store(8, a.IncrementCounter()); }", "cs_5_0"); if (!ps || !p2) return; reader_set(ps, v, 0); C(cl, Dispatch, 1, 1, 1); uav_barrier(NULL); buf_read(c, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o, 16); P_NUM("counter not at 0", o[0]); barrier(c, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE); barrier(b, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST); C(cl, CopyBufferRegion, b, 128, c, 4096, 4); barrier(b, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); buf_read(b, D3D12_RESOURCE_STATE_COPY_SOURCE, o, 32 * 4); for (i = 0; i < 10; i++) sum += o[i]; P_NUM("appended sum", sum);
    { UINT w[34]; buf_read(b, D3D12_RESOURCE_STATE_COMMON, w, sizeof w); P_NUM("counter", w[32]); } reader_run(p2, v, 0); show("increment", 3); REL(b); REL(c); REL(v); REL(ps); REL(p2);
}
PROBE_MAIN({ "heaps", s_heaps }, { "copy", s_copy }, { "buffers", s_buffers }, { "textures", s_textures }, { "bindless", s_two_tables }, { "counter", s_counter })
