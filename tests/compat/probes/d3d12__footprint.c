// d3d12:  GetCopyableFootprints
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

// GetCopyableFootprints: số chính xác theo tài liệu (hàng tròn 256 byte, mỗi subresource bắt đầu ở bội của 512).
static void fp(const char *name, const D3D12_RESOURCE_DESC *d, UINT first, UINT n, UINT64 base) {
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT f[32]; UINT rows[32]; UINT64 line[32], total = 7; UINT i; if (n > 32) n = 32; memset(f, 0, sizeof f); memset(rows, 0, sizeof rows); memset(line, 0, sizeof line);
    C(dev, GetCopyableFootprints, d, first, n, base, f, rows, line, &total);
    for (i = 0; i < n; i++) printf("%s sub %u = off %lld fmt %u %ux%ux%u pitch %u rows %u line %lld\n", name, first + i, (long long)f[i].Offset, (UINT)f[i].Footprint.Format, f[i].Footprint.Width, f[i].Footprint.Height, f[i].Footprint.Depth, f[i].Footprint.RowPitch, rows[i], (long long)line[i]);
    P_NUM(nm(name, "total"), total);
}
static void t2(const char *n, UINT f, UINT w, UINT h, UINT layers, UINT mips, UINT count) { D3D12_RESOURCE_DESC d = tex_desc((DXGI_FORMAT)f, w, h, layers, mips, D3D12_RESOURCE_FLAG_NONE); fp(n, &d, 0, count, 0); }
static void s_color(void) { if (!gpu_init()) return; t2("rgba8 100x50", 28, 100, 50, 1, 7, 7); t2("rgba8 64x64", 28, 64, 64, 1, 1, 1); t2("rgba8 65x1", 28, 65, 1, 1, 1, 1); t2("r8 1x1", 61, 1, 1, 1, 1, 1); t2("r8 257x3", 61, 257, 3, 1, 1, 1); t2("rgba32f 17x5", 2, 17, 5, 1, 2, 2); t2("rgba16f 33x33", 10, 33, 33, 1, 3, 3); t2("rgb32f 10x10", 6, 10, 10, 1, 1, 1); t2("r9g9b9e5 20x20", 67, 20, 20, 1, 1, 1); t2("bgr565 9x9", 85, 9, 9, 1, 1, 1); t2("typeless 8x8", 27, 8, 8, 1, 1, 1); t2("srgb 8x8", 29, 8, 8, 1, 1, 1); }
static void s_block(void) { if (!gpu_init()) return; t2("bc1 128x64", 71, 128, 64, 1, 8, 8); t2("bc3 256x256", 77, 256, 256, 1, 9, 9); t2("bc4 12x20", 80, 12, 20, 1, 3, 3); t2("bc5 4x4", 83, 4, 4, 1, 1, 1); t2("bc6h 60x36", 95, 60, 36, 1, 4, 4); t2("bc7 1024x512", 98, 1024, 512, 1, 11, 11); }
static void s_depth(void) { if (!gpu_init()) return; t2("d24s8 100x60", 45, 100, 60, 1, 1, 2); t2("r24g8 typeless", 44, 100, 60, 1, 2, 4); t2("d32s8 100x60", 20, 100, 60, 1, 1, 2); t2("r32g8x24 typeless", 19, 33, 20, 2, 2, 8); t2("d32 50x50", 40, 50, 50, 1, 1, 1); t2("d16 50x50", 55, 50, 50, 1, 1, 1); t2("r32 typeless", 39, 50, 50, 1, 1, 1); }
static void s_video(void) { if (!gpu_init()) return; t2("nv12 100x100", 103, 100, 100, 1, 1, 2); t2("nv12 1920x1080", 103, 1920, 1080, 1, 1, 2); t2("p010 640x360", 104, 640, 360, 1, 1, 2); t2("yuy2 64x64", 107, 64, 64, 1, 1, 1); }
static void s_volume(void) { D3D12_RESOURCE_DESC d; if (!gpu_init()) return; d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 33, 17, 9, 6, D3D12_RESOURCE_FLAG_NONE); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D; fp("volume", &d, 0, 6, 0); d = tex_desc(DXGI_FORMAT_BC1_UNORM, 32, 32, 8, 3, D3D12_RESOURCE_FLAG_NONE); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D; fp("volume bc1", &d, 0, 3, 0);
    d = tex_desc(DXGI_FORMAT_R16_FLOAT, 300, 1, 3, 2, D3D12_RESOURCE_FLAG_NONE); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D; fp("line array", &d, 0, 6, 0); t2("cube", 28, 16, 16, 6, 2, 12); t2("array", 61, 100, 3, 3, 2, 6); }
static void s_offsets(void) { D3D12_RESOURCE_DESC d; if (!gpu_init()) return; d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 100, 50, 2, 3, D3D12_RESOURCE_FLAG_NONE); fp("base 0", &d, 1, 3, 0); fp("base 512", &d, 1, 3, 512); fp("base 100", &d, 1, 3, 100); fp("base 1", &d, 0, 1, 1); fp("last", &d, 5, 1, 0); fp("zero count", &d, 0, 0, 0); d = buf_desc(1000, D3D12_RESOURCE_FLAG_NONE); fp("buffer 1000", &d, 0, 1, 0); fp("buffer base 300", &d, 0, 1, 300); d = buf_desc(1, D3D12_RESOURCE_FLAG_NONE); fp("buffer 1", &d, 0, 1, 0); }
static void s_mips0(void) { D3D12_RESOURCE_DESC d; if (!gpu_init()) return; d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 20, 12, 1, 0, D3D12_RESOURCE_FLAG_NONE); fp("mips 0", &d, 0, 5, 0); d.SampleDesc.Count = 4; d.MipLevels = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET; fp("msaa", &d, 0, 1, 0); }
static void s_bad(void) { D3D12_RESOURCE_DESC d; if (!gpu_init()) return; d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 16, 16, 1, 2, D3D12_RESOURCE_FLAG_NONE); fp("past end", &d, 2, 1, 0); fp("count past end", &d, 1, 2, 0); d.Format = DXGI_FORMAT_UNKNOWN; fp("no format", &d, 0, 1, 0); d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.Width = 0; fp("no width", &d, 0, 1, 0); d.Width = 16; d.MipLevels = 9; fp("too many mips", &d, 0, 1, 0); d.MipLevels = 1; d.SampleDesc.Count = 0; fp("no samples", &d, 0, 1, 0); d = tex_desc(DXGI_FORMAT_BC1_UNORM, 6, 6, 1, 1, D3D12_RESOURCE_FLAG_NONE); fp("bc1 6x6", &d, 0, 1, 0); d = buf_desc(100, D3D12_RESOURCE_FLAG_NONE); d.Format = DXGI_FORMAT_R8_UNORM; fp("buffer with format", &d, 0, 1, 0); }
static void s_partial(void) { D3D12_RESOURCE_DESC d; D3D12_PLACED_SUBRESOURCE_FOOTPRINT f; UINT r = 9; UINT64 l = 9, t = 9; if (!gpu_init()) return; d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 77, 5, 1, 1, D3D12_RESOURCE_FLAG_NONE); C(dev, GetCopyableFootprints, &d, 0, 1, 0, NULL, NULL, NULL, &t); P_NUM("total only", t); C(dev, GetCopyableFootprints, &d, 0, 1, 0, NULL, &r, NULL, NULL); P_NUM("rows only", r); C(dev, GetCopyableFootprints, &d, 0, 1, 0, NULL, NULL, &l, NULL); P_NUM("line only", l); memset(&f, 0, sizeof f); C(dev, GetCopyableFootprints, &d, 0, 1, 0, &f, NULL, NULL, NULL); P_NUM("pitch only", f.Footprint.RowPitch); C(dev, GetCopyableFootprints, &d, 0, 1, 0, NULL, NULL, NULL, NULL); P_NUM("nothing asked", 1); }
PROBE_MAIN({ "color", s_color }, { "block", s_block }, { "depth", s_depth }, { "video", s_video }, { "volume", s_volume }, { "offsets", s_offsets }, { "mips0_msaa", s_mips0 }, { "bad", s_bad }, { "partial", s_partial })
