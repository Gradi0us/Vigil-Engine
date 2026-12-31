// d3d12:  chép buffer, ảnh, ảnh nén, chiều sâu, rào, chung chỗ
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
#define DEST D3D12_RESOURCE_STATE_COPY_DEST
static UINT px[4096]; static D3D12_TEXTURE_COPY_LOCATION loc_sub(ID3D12Resource *r, UINT i) { D3D12_TEXTURE_COPY_LOCATION a; memset(&a, 0, sizeof a); a.pResource = r; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; a.SubresourceIndex = i; return a; }
static D3D12_TEXTURE_COPY_LOCATION loc_buf(ID3D12Resource *r, UINT64 off, DXGI_FORMAT f, UINT w, UINT h, UINT d, UINT pitch) { D3D12_TEXTURE_COPY_LOCATION a; memset(&a, 0, sizeof a); a.pResource = r; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint.Offset = off; a.PlacedFootprint.Footprint.Format = f; a.PlacedFootprint.Footprint.Width = w; a.PlacedFootprint.Footprint.Height = h; a.PlacedFootprint.Footprint.Depth = d; a.PlacedFootprint.Footprint.RowPitch = pitch; return a; }
static D3D12_BOX box(UINT l, UINT t, UINT f, UINT r, UINT b, UINT k) { D3D12_BOX x; x.left = l; x.top = t; x.front = f; x.right = r; x.bottom = b; x.back = k; return x; }
static ID3D12Resource *ramp(UINT64 size) { ID3D12Resource *u = buf_new(D3D12_HEAP_TYPE_UPLOAD, size, 0); UINT *m = NULL, i; if (!u || FAILED(C(u, Map, 0, NULL, (void **)&m)) || !m) return NULL; for (i = 0; i < size / 4; i++) m[i] = i; return u; } // từ thứ i mang giá trị i
static void grid(const char *n, UINT w, UINT h) { UINT x, y; for (y = 0; y < h; y++) { printf("%s row %u :", n, y); for (x = 0; x < w; x++) printf(" %x", px[y * w + x]); printf("\n"); } }
static ID3D12Resource *tex(DXGI_FORMAT f, UINT w, UINT h, UINT l, UINT m) { D3D12_RESOURCE_DESC d = tex_desc(f, w, h, l, m, 0); return res_new(D3D12_HEAP_TYPE_DEFAULT, &d, DEST, NULL); }
static void s_buffer(void) {
    ID3D12Resource *u, *d, *e; if (!gpu_init()) return; u = ramp(1024); d = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, 0); e = buf_new(D3D12_HEAP_TYPE_DEFAULT, 256, 0); if (!u || !d || !e) return; C(cl, CopyBufferRegion, d, 16, u, 100, 32); C(cl, CopyBufferRegion, d, 65, u, 402, 3); C(cl, CopyBufferRegion, d, 80, u, 0, 0); buf_read(d, DEST, px, 96); grid("regions", 24, 1);
    barrier(d, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE); C(cl, CopyResource, e, d); buf_read(e, DEST, px, 96); P_NUM("copy resource", px[4]); C(cl, CopyBufferRegion, e, 0, u, 512, 128); C(cl, CopyBufferRegion, e, 64, u, 0, 64); buf_read(e, DEST, px, 128); P_NUM("later copy wins", px[17]); P_NUM("earlier copy kept", px[3]); REL(u); REL(d); REL(e);
}
static void s_region(void) {
    ID3D12Resource *u, *t, *v, *b; D3D12_TEXTURE_COPY_LOCATION a, s; D3D12_BOX x; if (!gpu_init()) return; u = ramp(65536); t = tex(RGBA8, 8, 8, 1, 2); v = tex(RGBA8, 8, 8, 1, 1); b = buf_new(D3D12_HEAP_TYPE_READBACK, 4096, 0); if (!u || !t || !v || !b) return; a = loc_sub(t, 0); s = loc_buf(u, 512, RGBA8, 8, 8, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); tex_read(t, 0, DEST, px, 256); grid("upload", 8, 3); x = box(2, 1, 0, 5, 3, 1); C(cl, CopyTextureRegion, &a, 4, 5, 0, &s, &x); a = loc_sub(t, 1); x = box(0, 0, 0, 4, 4, 1); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, &x); tex_read(t, 0, DEST, px, 256); grid("box into texture", 8, 8); tex_read(t, 1, DEST, px, 64); grid("mip", 4, 2);
    barrier(t, DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); a = loc_sub(v, 0); s = loc_sub(t, 0); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); s = loc_sub(t, 1); x = box(1, 1, 0, 3, 3, 1); C(cl, CopyTextureRegion, &a, 6, 6, 0, &s, &x); tex_read(v, 0, DEST, px, 256); grid("texture to texture", 8, 8); a = loc_buf(b, 256 * 0, RGBA8, 16, 8, 1, 256); s = loc_sub(t, 0); x = box(4, 5, 0, 7, 7, 1); C(cl, CopyTextureRegion, &a, 3, 1, 0, &s, &x); P_HR("readback close", gpu_run()); { UINT *m = NULL; C(b, Map, 0, NULL, (void **)&m); if (m) { P_NUM("readback 3 1", m[64 + 3]); P_NUM("readback 5 2", m[128 + 5]); P_NUM("readback outside", m[64 + 6]); C(b, Unmap, 0, NULL); } } REL(u); REL(t); REL(v); REL(b);
}
static void s_block(void) { // ảnh nén: chép theo khối, và chép qua ảnh UINT cùng cỡ khối
    ID3D12Resource *u, *t, *v, *w; D3D12_TEXTURE_COPY_LOCATION a, s; D3D12_BOX x; if (!gpu_init()) return; u = ramp(65536); t = tex(DXGI_FORMAT_BC1_UNORM, 16, 16, 1, 3); v = tex(DXGI_FORMAT_BC1_UNORM, 16, 16, 1, 1); w = tex(DXGI_FORMAT_R32G32_UINT, 4, 4, 1, 1); if (!u || !t || !v || !w) return; a = loc_sub(t, 0); s = loc_buf(u, 0, DXGI_FORMAT_BC1_UNORM, 16, 16, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); x = box(4, 8, 0, 12, 12, 1); C(cl, CopyTextureRegion, &a, 8, 0, 0, &s, &x); a = loc_sub(t, 2); s = loc_buf(u, 1024, DXGI_FORMAT_BC1_UNORM, 4, 4, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); tex_read(t, 0, DEST, px, 128); grid("bc1", 8, 4); tex_read(t, 2, DEST, px, 8); grid("bc1 mip 2", 2, 1);
    barrier(t, DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); a = loc_sub(v, 0); s = loc_sub(t, 0); x = box(8, 4, 0, 16, 12, 1); C(cl, CopyTextureRegion, &a, 0, 8, 0, &s, &x); tex_read(v, 0, DEST, px, 128); P_NUM("block to block", px[8 * 2 + 1]); a = loc_sub(w, 0); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); tex_read(w, 0, DEST, px, 128); grid("bc1 as uint", 8, 2); REL(u); REL(t); REL(v); REL(w);
}
static void s_volume(void) { ID3D12Resource *u, *t; D3D12_RESOURCE_DESC d; D3D12_TEXTURE_COPY_LOCATION a, s; D3D12_BOX x; if (!gpu_init()) return; u = ramp(65536); d = tex_desc(RGBA8, 4, 4, 4, 1, 0); d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D; t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, DEST, NULL); if (!u || !t) return; a = loc_sub(t, 0); s = loc_buf(u, 0, RGBA8, 4, 4, 4, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); x = box(1, 1, 2, 3, 2, 4); C(cl, CopyTextureRegion, &a, 0, 3, 0, &s, &x); tex_read(t, 0, DEST, px, 256); grid("volume", 4, 16); REL(u); REL(t); }
static void s_array(void) { // chép cả ảnh nhiều lớp nhiều mip bằng CopyResource
    ID3D12Resource *u, *t, *v; UINT i; if (!gpu_init()) return; u = ramp(65536); t = tex(DXGI_FORMAT_R32_UINT, 4, 4, 3, 3); v = tex(DXGI_FORMAT_R32_FLOAT, 4, 4, 3, 3); if (!u || !t || !v) return; for (i = 0; i < 9; i++) { UINT w = 4u >> (i % 3); D3D12_TEXTURE_COPY_LOCATION a = loc_sub(t, i), s = loc_buf(u, 512 * i, DXGI_FORMAT_R32_UINT, w, w, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); } barrier(t, DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); C(cl, CopyResource, v, t); for (i = 0; i < 9; i++) { tex_read(v, i, DEST, px, 64); P_NUM(nmi("sub first", (int)i), px[0]); } tex_read(v, 6, DEST, px, 64); P_NUM("last texel layer 2", px[15]); REL(u); REL(t); REL(v);
}
static void s_depth(void) { // chép từng mặt của D24S8 và D32 với ảnh màu
    ID3D12Resource *u, *t, *b; D3D12_RESOURCE_DESC d; D3D12_TEXTURE_COPY_LOCATION a, s; unsigned char st[64]; float *f; UINT i; if (!gpu_init()) return; u = ramp(4096); d = tex_desc(DXGI_FORMAT_D32_FLOAT_S8X24_UINT, 8, 8, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, DEST, NULL); d = tex_desc(DXGI_FORMAT_R32_TYPELESS, 8, 8, 1, 1, 0); b = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, DEST, NULL); if (!u || !t || !b) return; C(u, Map, 0, NULL, (void **)&f); for (i = 0; i < 1024; i++) f[i] = (float)i / 1024; a = loc_sub(t, 0); s = loc_buf(u, 0, DXGI_FORMAT_R32_TYPELESS, 8, 8, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); a = loc_sub(t, 1); s = loc_buf(u, 1024, DXGI_FORMAT_R8_TYPELESS, 8, 8, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); tex_read(t, 0, DEST, px, 256); P_HR("depth 1 1", px[9]); tex_read(t, 1, DEST, st, 64); P_HEX("stencil row", st, 8); barrier(t, DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); a = loc_sub(b, 0); s = loc_sub(t, 0); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); tex_read(b, 0, DEST, px, 256); P_HR("depth to color", px[9]); REL(u); REL(t); REL(b);
}
static void s_alias(void) { // hai ảnh chung một chỗ trong heap, đổi qua lại bằng aliasing barrier
    D3D12_HEAP_DESC h; ID3D12Heap *m = NULL; ID3D12Resource *a = NULL, *b = NULL; D3D12_RESOURCE_DESC d = tex_desc(RGBA8, 16, 16, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); D3D12_RESOURCE_BARRIER q; ID3D12DescriptorHeap *v; float red[4] = { 1, 0, 0, 1 }, blue[4] = { 0, 0, 1, 1 }; const D3D12_RESOURCE_STATES R = D3D12_RESOURCE_STATE_RENDER_TARGET; if (!gpu_init()) return; memset(&h, 0, sizeof h); h.SizeInBytes = 1 << 20; h.Properties = heap_props(D3D12_HEAP_TYPE_DEFAULT); h.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES; C(dev, CreateHeap, &h, &IID_ID3D12Heap, (void **)&m); v = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, 0); if (!m || !v) return; P_HR("first", C(dev, CreatePlacedResource, m, 0, &d, R, NULL, &IID_ID3D12Resource, (void **)&a)); P_HR("second", C(dev, CreatePlacedResource, m, 0, &d, R, NULL, &IID_ID3D12Resource, (void **)&b)); if (!a || !b) return; C(dev, CreateRenderTargetView, a, NULL, cpu_at(v, 0)); C(dev, CreateRenderTargetView, b, NULL, cpu_at(v, 1)); C(cl, DiscardResource, a, NULL); C(cl, ClearRenderTargetView, cpu_at(v, 0), red, 0, NULL); tex_read(a, 0, R, px, 1024); P_HR("a", px[100]); memset(&q, 0, sizeof q); q.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING; q.Aliasing.pResourceBefore = a; q.Aliasing.pResourceAfter = b; C(cl, ResourceBarrier, 1, &q); C(cl, DiscardResource, b, NULL); C(cl, ClearRenderTargetView, cpu_at(v, 1), blue, 0, NULL); tex_read(b, 0, R, px, 1024); P_HR("b", px[100]); q.Aliasing.pResourceBefore = NULL; q.Aliasing.pResourceAfter = a; C(cl, ResourceBarrier, 1, &q); C(cl, DiscardResource, a, NULL); C(cl, ClearRenderTargetView, cpu_at(v, 0), red, 0, NULL); tex_read(a, 0, R, px, 1024); P_HR("a again", px[100]); REL(a); REL(b); REL(m); REL(v);
}
static void s_barriers(void) { // rào từng subresource, rào tách đôi, tự lên trạng thái (promotion)
    ID3D12Resource *u, *t, *w; D3D12_RESOURCE_BARRIER q[2]; D3D12_TEXTURE_COPY_LOCATION a, s; D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R32_UINT, 4, 4, 1, 2, 0); if (!gpu_init()) return; u = ramp(4096); t = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_COMMON, NULL); w = tex(DXGI_FORMAT_R32_UINT, 4, 4, 1, 1); if (!u || !t || !w) return; a = loc_sub(t, 0); s = loc_buf(u, 0, DXGI_FORMAT_R32_UINT, 4, 4, 1, 256); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, NULL); memset(q, 0, sizeof q); q[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; q[0].Transition.pResource = t; q[0].Transition.Subresource = 0; q[0].Transition.StateBefore = DEST; q[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE; C(cl, ResourceBarrier, 1, q); a = loc_sub(t, 1); s = loc_sub(t, 0); { D3D12_BOX x = box(2, 2, 0, 4, 4, 1); C(cl, CopyTextureRegion, &a, 0, 0, 0, &s, &x); } P_HR("mip from mip", gpu_run()); q[0].Transition.Subresource = 1; q[0].Transition.StateBefore = DEST; q[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE; q[0].Flags = D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY; q[1] = q[0]; q[1].Flags = D3D12_RESOURCE_BARRIER_FLAG_END_ONLY; C(cl, ResourceBarrier, 1, q); C(cl, ResourceBarrier, 1, q + 1); a = loc_sub(w, 0); s = loc_sub(t, 1); C(cl, CopyTextureRegion, &a, 1, 1, 0, &s, NULL); P_HR("split", gpu_run()); tex_read(w, 0, DEST, px, 64); P_NUM("value", px[10]); P_HR("removed", C0(dev, GetDeviceRemovedReason)); REL(u); REL(t); REL(w);
}
static void s_immediate(void) { // WriteBufferImmediate: dấu mốc theo dõi GPU
    ID3D12GraphicsCommandList2 *l = NULL; ID3D12Resource *b; D3D12_WRITEBUFFERIMMEDIATE_PARAMETER p[3]; D3D12_WRITEBUFFERIMMEDIATE_MODE m[3] = { D3D12_WRITEBUFFERIMMEDIATE_MODE_DEFAULT, D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN, D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT }; UINT *o = NULL, i; if (!gpu_init()) return; if (FAILED(C(cl, QueryInterface, &IID_ID3D12GraphicsCommandList2, (void **)&l))) { P_SKIP("list2"); return; } b = buf_new(D3D12_HEAP_TYPE_READBACK, 64, 0); if (!b) return; for (i = 0; i < 3; i++) { p[i].Dest = C0(b, GetGPUVirtualAddress) + 8 * i; p[i].Value = 100 + i; } C(l, WriteBufferImmediate, 3, p, m); p[0].Value = 500; C(l, WriteBufferImmediate, 1, p, NULL); C0(l, Release); P_HR("close", gpu_run()); C(b, Map, 0, NULL, (void **)&o); if (o) P_HEX("values", o, 24); REL(b);
}
PROBE_MAIN({ "buffer", s_buffer }, { "region", s_region }, { "block", s_block }, { "volume", s_volume }, { "array", s_array }, { "depth", s_depth }, { "alias", s_alias }, { "barriers", s_barriers }, { "immediate", s_immediate })
