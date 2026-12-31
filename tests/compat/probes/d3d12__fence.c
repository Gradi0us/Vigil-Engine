// d3d12:  fence với event, CPU và GPU báo hiệu, chờ chéo hàng đợi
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

static ID3D12Fence *fence_new(UINT64 v) { ID3D12Fence *f = NULL; C(dev, CreateFence, v, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f); return f; }
#define DONE(f) (long long)C0(f, GetCompletedValue)
static void s_cpu(void) {
    ID3D12Fence *f; HANDLE e; if (!gpu_init()) return; f = fence_new(5); e = CreateEventW(NULL, FALSE, FALSE, NULL); if (!f) return;
    P_NUM("initial", DONE(f)); P_HR("signal 9", C(f, Signal, 9)); P_NUM("value 9", DONE(f)); P_HR("signal back 3", C(f, Signal, 3)); P_NUM("value 3", DONE(f)); P_HR("signal same", C(f, Signal, 3)); P_HR("signal 0", C(f, Signal, 0)); P_NUM("value 0", DONE(f));
    P_HR("signal big", C(f, Signal, 0x123456789abull)); P_NUM("value big", DONE(f)); C(f, Signal, 10);
    P_HR("event passed", C(f, SetEventOnCompletion, 10, e)); P_NUM("set at once", WaitForSingleObject(e, 0)); P_HR("event lower", C(f, SetEventOnCompletion, 4, e)); P_NUM("lower set at once", WaitForSingleObject(e, 0)); P_HR("event zero", C(f, SetEventOnCompletion, 0, e)); P_NUM("zero set at once", WaitForSingleObject(e, 0));
    P_HR("event future", C(f, SetEventOnCompletion, 12, e)); P_NUM("future unset", WaitForSingleObject(e, 30)); C(f, Signal, 11); P_NUM("11 unset", WaitForSingleObject(e, 30)); C(f, Signal, 20); P_NUM("20 passes 12", WaitForSingleObject(e, 2000)); P_NUM("only once", WaitForSingleObject(e, 30));
    P_HR("null event passed", C(f, SetEventOnCompletion, 20, NULL)); CloseHandle(e); C0(f, Release);
}
static void s_flags(void) {
    static const UINT fl[] = { 0, 1, 0x80 }; int i; if (!gpu_init()) return;
    for (i = 0; i < COUNT(fl); i++) { ID3D12Fence *f = NULL; ID3D12Fence1 *g = NULL; HRESULT hr; hr = C(dev, CreateFence, 1, (D3D12_FENCE_FLAGS)fl[i], &IID_ID3D12Fence, (void **)&f); P_HR(nmi("create flags", (int)fl[i]), hr); if (!f) continue; P_HR(nmi("fence1", (int)fl[i]), C(f, QueryInterface, &IID_ID3D12Fence1, (void **)&g)); if (g) { P_NUM(nmi("creation flags", (int)fl[i]), C0(g, GetCreationFlags)); C0(g, Release); } C0(f, Release); }
    { void *o = (void *)(size_t)1; P_HR("wrong iid", C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Resource, &o)); P_NUM("wrong iid null", o == NULL); }
}
static DWORD WINAPI late_signal(LPVOID p) { Sleep(60); C((ID3D12Fence *)p, Signal, 7); return 0; }
static void s_block(void) { // event NULL: hàm tự ngủ tới khi fence tới giá trị
    ID3D12Fence *f; HANDLE t; if (!gpu_init()) return; f = fence_new(0); if (!f) return; t = CreateThread(NULL, 0, late_signal, f, 0, NULL); P_HR("blocks", C(f, SetEventOnCompletion, 7, NULL)); P_NUM("value after", DONE(f)); WaitForSingleObject(t, 2000); CloseHandle(t); C0(f, Release);
}
static void s_events(void) { // nhiều người chờ trên một fence; một event cho nhiều giá trị
    ID3D12Fence *f; HANDLE e[4]; int i; if (!gpu_init()) return; f = fence_new(0); if (!f) return; for (i = 0; i < 4; i++) { e[i] = CreateEventW(NULL, TRUE, FALSE, NULL); C(f, SetEventOnCompletion, (UINT64)(i + 1), e[i]); }
    C(f, Signal, 2); P_NUM("1 set", WaitForSingleObject(e[0], 1000)); P_NUM("2 set", WaitForSingleObject(e[1], 1000)); P_NUM("3 unset", WaitForSingleObject(e[2], 20)); C(f, Signal, 0); C(f, Signal, 4); P_NUM("3 set", WaitForSingleObject(e[2], 1000)); P_NUM("4 set", WaitForSingleObject(e[3], 1000));
    ResetEvent(e[0]); C(f, SetEventOnCompletion, 6, e[0]); C(f, SetEventOnCompletion, 8, e[0]); C(f, Signal, 6); P_NUM("shared event first", WaitForSingleObject(e[0], 1000)); ResetEvent(e[0]); P_NUM("shared event waits", WaitForSingleObject(e[0], 20)); C(f, Signal, 8); P_NUM("shared event second", WaitForSingleObject(e[0], 1000));
    ResetEvent(e[0]); C(f, SetEventOnCompletion, 50, e[0]); C0(f, Release); P_NUM("released fence leaves event", WaitForSingleObject(e[0], 20)); for (i = 0; i < 4; i++) CloseHandle(e[i]);
}
static void s_gpu(void) {
    ID3D12Fence *f, *g; HANDLE e; ID3D12CommandQueue *c, *k; if (!gpu_init()) return; f = fence_new(0); g = fence_new(0); e = CreateEventW(NULL, FALSE, FALSE, NULL); c = queue_new(D3D12_COMMAND_LIST_TYPE_COMPUTE); k = queue_new(D3D12_COMMAND_LIST_TYPE_COPY); if (!f || !g || !c || !k) return;
    P_HR("queue signal", C(queue, Signal, f, 1)); C(f, SetEventOnCompletion, 1, e); P_NUM("gpu signal seen", WaitForSingleObject(e, 5000)); P_NUM("value", DONE(f));
    P_HR("wait passed", C(queue, Wait, f, 1)); C(queue, Signal, f, 2); C(f, SetEventOnCompletion, 2, e); P_NUM("passed wait does not block", WaitForSingleObject(e, 5000));
    P_HR("wait future", C(queue, Wait, g, 1)); C(queue, Signal, f, 3); C(f, SetEventOnCompletion, 3, e); P_NUM("blocked", WaitForSingleObject(e, 60)); P_NUM("blocked value", DONE(f)); C(g, Signal, 1); P_NUM("cpu releases gpu", WaitForSingleObject(e, 5000));
    C(c, Wait, g, 5); C(c, Signal, f, 4); C(k, Wait, f, 4); C(k, Signal, g, 9); C(queue, Wait, g, 9); C(queue, Signal, f, 10); C(f, SetEventOnCompletion, 10, e); P_NUM("chain blocked", WaitForSingleObject(e, 60)); C(g, Signal, 5); P_NUM("chain of three queues", WaitForSingleObject(e, 5000)); P_NUM("chain end", DONE(f)); P_NUM("chain middle", DONE(g));
    P_HR("gpu signal lower", C(queue, Signal, f, 6)); queue_wait(queue); P_NUM("gpu lowered", DONE(f)); P_HR("gpu signal same", C(queue, Signal, fence, fence_at)); CloseHandle(e); REL(f); REL(g); REL(c); REL(k);
}
static void s_multi(void) {
    ID3D12Device1 *d = NULL; ID3D12Fence *f[3]; UINT64 v[3] = { 1, 2, 3 }; HANDLE e; int i; if (!gpu_init()) return; if (FAILED(C(dev, QueryInterface, &IID_ID3D12Device1, (void **)&d))) { P_SKIP("device1"); return; } e = CreateEventW(NULL, FALSE, FALSE, NULL); for (i = 0; i < 3; i++) if (!(f[i] = fence_new(0))) return;
    P_HR("all", C(d, SetEventOnMultipleFenceCompletion, f, v, 3, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ALL, e)); P_NUM("all unset", WaitForSingleObject(e, 20)); C(f[0], Signal, 1); C(f[1], Signal, 2); P_NUM("two of three", WaitForSingleObject(e, 20)); C(f[2], Signal, 3); P_NUM("all set", WaitForSingleObject(e, 2000));
    P_HR("all passed", C(d, SetEventOnMultipleFenceCompletion, f, v, 3, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ALL, e)); P_NUM("all passed set", WaitForSingleObject(e, 1000)); P_HR("all passed null event", C(d, SetEventOnMultipleFenceCompletion, f, v, 3, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ALL, NULL));
    v[0] = v[1] = v[2] = 10; P_HR("any", C(d, SetEventOnMultipleFenceCompletion, f, v, 3, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ANY, e)); P_NUM("any unset", WaitForSingleObject(e, 20)); C(f[1], Signal, 10); P_NUM("any set", WaitForSingleObject(e, 2000));
    P_HR("zero fences", C(d, SetEventOnMultipleFenceCompletion, f, v, 0, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ALL, NULL)); CloseHandle(e); for (i = 0; i < 3; i++) C0(f[i], Release); C0(d, Release);
}
// "all" ở trên phải trả về ngay cả khi chưa fence nào xong: đo riêng, vì bản chạy sai sẽ đứng tại đây
static ID3D12Fence *late[2]; static DWORD WINAPI late_two(LPVOID p) { (void)p; Sleep(300); C(late[0], Signal, 1); C(late[1], Signal, 1); return 0; }
static void s_multi_returns(void) {
    ID3D12Device1 *d = NULL; UINT64 v[2] = { 1, 1 }; HANDLE e, t; ULONGLONG a; if (!gpu_init()) return; if (FAILED(C(dev, QueryInterface, &IID_ID3D12Device1, (void **)&d))) { P_SKIP("device1"); return; } late[0] = fence_new(0); late[1] = fence_new(0); e = CreateEventW(NULL, FALSE, FALSE, NULL);
    t = CreateThread(NULL, 0, late_two, NULL, 0, NULL); a = GetTickCount64(); P_HR("call", C(d, SetEventOnMultipleFenceCompletion, late, v, 2, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ALL, e)); P_NUM("returns before signal", GetTickCount64() - a < 200); P_NUM("event", WaitForSingleObject(e, 3000)); WaitForSingleObject(t, 3000); CloseHandle(t); CloseHandle(e); REL(late[0]); REL(late[1]); C0(d, Release);
}
static void s_shared(void) {
    ID3D12Fence *f = NULL, *g = NULL; HANDLE h = NULL, n = NULL; DWORD fl = 0; if (!gpu_init()) return;
    P_HR("create", C(dev, CreateFence, 3, D3D12_FENCE_FLAG_SHARED, &IID_ID3D12Fence, (void **)&f)); if (!f) return;
    P_HR("handle", C(dev, CreateSharedHandle, (ID3D12DeviceChild *)f, NULL, GENERIC_ALL, NULL, &h)); P_NUM("handle set", h != NULL); if (h) { P_NUM("real handle", GetHandleInformation(h, &fl)); P_HR("open", C(dev, OpenSharedHandle, h, &IID_ID3D12Fence, (void **)&g)); if (g) { P_NUM("opened value", DONE(g)); C(f, Signal, 8); P_NUM("seen by other", DONE(g)); C(queue, Signal, g, 12); queue_wait(queue); P_NUM("gpu signal seen by first", DONE(f)); REL(g); } P_NUM("close", CloseHandle(h)); }
    P_HR("named", C(dev, CreateSharedHandle, (ID3D12DeviceChild *)f, NULL, GENERIC_ALL, L"VigilProbeFence", &h)); if (h) { P_HR("open name", C(dev, OpenSharedHandleByName, L"VigilProbeFence", GENERIC_ALL, &n)); if (n) CloseHandle(n); CloseHandle(h); } n = NULL; P_HR("open missing name", C(dev, OpenSharedHandleByName, L"VigilProbeNoSuch", GENERIC_ALL, &n));
    REL(f); C(dev, CreateFence, 3, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f); h = NULL; if (f) P_HR("handle of private fence", C(dev, CreateSharedHandle, (ID3D12DeviceChild *)f, NULL, GENERIC_ALL, NULL, &h)); if (h) CloseHandle(h); REL(f);
}
static void s_ring(void) { // nhịp khung hình của game: ba allocator xoay vòng, fence tăng dần
    ID3D12CommandAllocator *a[3] = { 0 }; UINT64 at[3] = { 0 }; ID3D12Resource *s, *d; UINT *m = NULL, *o = NULL; int i, bad = 0; if (!gpu_init()) return; for (i = 0; i < 3; i++) { C(dev, CreateCommandAllocator, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void **)&a[i]); if (!a[i]) return; }
    s = buf_new(D3D12_HEAP_TYPE_UPLOAD, 1024, D3D12_RESOURCE_FLAG_NONE); d = buf_new(D3D12_HEAP_TYPE_READBACK, 1024, D3D12_RESOURCE_FLAG_NONE); if (!s || !d) return; C(s, Map, 0, NULL, (void **)&m); C(d, Map, 0, NULL, (void **)&o); C0(cl, Close); if (!m || !o) return;
    for (i = 0; i < 120; i++) { int k = i % 3; ID3D12CommandList *l = (ID3D12CommandList *)cl; if (C0(fence, GetCompletedValue) < at[k]) { C(fence, SetEventOnCompletion, at[k], fence_ev); if (WaitForSingleObject(fence_ev, 5000)) bad++; } if (i >= 3 && o[k * 64] != (UINT)(i - 3) * 7) bad++; if (FAILED(C0(a[k], Reset))) bad++; if (FAILED(C(cl, Reset, a[k], NULL))) bad++; m[k * 64] = (UINT)i * 7; C(cl, CopyBufferRegion, d, (UINT64)k * 256, s, (UINT64)k * 256, 4); if (FAILED(C0(cl, Close))) bad++; C(queue, ExecuteCommandLists, 1, &l); C(queue, Signal, fence, at[k] = ++fence_at); }
    P_NUM("wait", queue_wait(queue)); P_NUM("bad frames", bad); P_NUM("last", o[2 * 64]); C0(alloc, Reset); C(cl, Reset, alloc, NULL); for (i = 0; i < 3; i++) REL(a[i]); REL(s); REL(d);
}
PROBE_MAIN({ "cpu", s_cpu }, { "flags", s_flags }, { "block", s_block }, { "events", s_events }, { "gpu", s_gpu }, { "multi", s_multi }, { "multi_returns", s_multi_returns }, { "shared", s_shared }, { "ring", s_ring })
