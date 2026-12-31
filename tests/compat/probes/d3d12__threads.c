// d3d12:  ghi lệnh, tạo đồ, nộp lệnh từ nhiều luồng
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

#define NT 6
static volatile LONG bad_; static HANDLE go_; typedef struct { int i; ID3D12GraphicsCommandList *l; ID3D12CommandAllocator *a; } Job; static Job job_[NT];
static int run_all(LPTHREAD_START_ROUTINE f) { HANDLE t[NT]; int i; DWORD r; go_ = CreateEventW(NULL, TRUE, FALSE, NULL); bad_ = 0; for (i = 0; i < NT; i++) { job_[i].i = i; t[i] = CreateThread(NULL, 0, f, &job_[i], 0, NULL); } SetEvent(go_); r = WaitForMultipleObjects(NT, t, TRUE, 30000); for (i = 0; i < NT; i++) CloseHandle(t[i]); CloseHandle(go_); return r == WAIT_OBJECT_0; }
static void lists(D3D12_COMMAND_LIST_TYPE ty) { int i; for (i = 0; i < NT; i++) { REL(job_[i].l); REL(job_[i].a); C(dev, CreateCommandAllocator, ty, &IID_ID3D12CommandAllocator, (void **)&job_[i].a); if (job_[i].a) C(dev, CreateCommandList, 0, ty, job_[i].a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&job_[i].l); if (!job_[i].l) bad_++; } }
#define TRY(e) do { if (FAILED(e)) InterlockedIncrement(&bad_); } while (0)
static ID3D12Resource *t_, *u_; static ID3D12DescriptorHeap *h_, *v_; static ID3D12RootSignature *rs_, *rc_; static ID3D12PipelineState *ps_, *cs_;
static const char hv[] = "float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1); }", hp[] = "cbuffer k : register(b0) { float4 c; }; float4 main() : SV_Target { return c; }";
static DWORD WINAPI record(LPVOID p) { // mỗi luồng vẽ 16 hàng của mình vào chung một ảnh
    Job *j = (Job *)p; D3D12_CPU_DESCRIPTOR_HANDLE c = cpu_at(h_, 0); D3D12_VIEWPORT v; int k; WaitForSingleObject(go_, 5000); memset(&v, 0, sizeof v); v.Width = 64; v.Height = 96; v.MaxDepth = 1; C(j->l, SetGraphicsRootSignature, rs_); C(j->l, SetPipelineState, ps_); C(j->l, OMSetRenderTargets, 1, &c, FALSE, NULL); C(j->l, RSSetViewports, 1, &v); C(j->l, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    for (k = 0; k < 256; k++) { D3D12_RECT r; float f[4]; r.left = (k % 16) * 4; r.right = r.left + 4; r.top = j->i * 16 + k / 16; r.bottom = r.top + 1; f[0] = (float)(k & 1); f[1] = (float)(j->i & 1); f[2] = (float)(j->i >> 1 & 1); f[3] = 1; C(j->l, RSSetScissorRects, 1, &r); C(j->l, SetGraphicsRoot32BitConstants, 0, 4, f, 0); C(j->l, DrawInstanced, 3, 1, 0, 0); } TRY(C0(j->l, Close)); return 0;
}
static void s_record(void) {
    D3D12_ROOT_PARAMETER p = rp_const(0, 4); ID3DBlob *a, *b; D3D12_GRAPHICS_PIPELINE_STATE_DESC g; D3D12_RESOURCE_DESC d = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 64, 96, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); static UINT px[64 * 96]; ID3D12CommandList *l[NT]; int i, x, y, wrong = 0, round; if (!gpu_init()) return; rs_ = root_new(&p, 1, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); a = hlsl(hv, "main", "vs_5_0"); b = hlsl(hp, "main", "ps_5_0"); if (!rs_ || !a || !b) return; gfx_desc(&g, rs_, a, b, DXGI_FORMAT_R8G8B8A8_UNORM); ps_ = gfx_new(&g); t_ = res_new(D3D12_HEAP_TYPE_DEFAULT, &d, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL); h_ = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, 0); if (!ps_ || !t_ || !h_) return; C(dev, CreateRenderTargetView, t_, NULL, cpu_at(h_, 0));
    for (round = 0; round < 3; round++) { float z[4] = { 0 }; lists(D3D12_COMMAND_LIST_TYPE_DIRECT); C(cl, ClearRenderTargetView, cpu_at(h_, 0), z, 0, NULL); gpu_run(); P_NUM(nmi("joined", round), run_all(record)); P_NUM(nmi("errors", round), bad_); for (i = 0; i < NT; i++) l[i] = (ID3D12CommandList *)job_[NT - 1 - i].l; C(queue, ExecuteCommandLists, NT, l); P_NUM(nmi("wait", round), queue_wait(queue)); tex_read(t_, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, px, sizeof px); for (y = 0; y < 96; y++) for (x = 0; x < 64; x++) { UINT k = (UINT)x / 4, j = (UINT)y / 16, want = 0xff000000u | (k & 1 ? 0xffu : 0) | (j & 1 ? 0xff00u : 0) | (j & 2 ? 0xff0000u : 0); wrong += px[y * 64 + x] != want; } P_NUM(nmi("wrong pixels", round), wrong); } REL(a); REL(b); REL(ps_); REL(rs_); REL(t_); REL(h_);
}
static DWORD WINAPI create(LPVOID p) { // tạo và bỏ đồ cùng lúc từ nhiều luồng
    Job *j = (Job *)p; int k; WaitForSingleObject(go_, 5000); for (k = 0; k < 40; k++) { ID3D12Resource *b = NULL, *t = NULL; ID3D12DescriptorHeap *h = NULL; ID3D12Fence *f = NULL; D3D12_HEAP_PROPERTIES hp_ = heap_props(D3D12_HEAP_TYPE_UPLOAD), hd = heap_props(D3D12_HEAP_TYPE_DEFAULT); D3D12_RESOURCE_DESC d = buf_desc(1024 + k * 100, 0), e = tex_desc(DXGI_FORMAT_R8G8B8A8_UNORM, 32 + k, 32, 1, 1, 0); D3D12_DESCRIPTOR_HEAP_DESC q; UINT *m = NULL; memset(&q, 0, sizeof q); q.NumDescriptors = 64; q.Flags = k & 1 ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        TRY(C(dev, CreateCommittedResource, &hp_, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, &IID_ID3D12Resource, (void **)&b)); TRY(C(dev, CreateCommittedResource, &hd, D3D12_HEAP_FLAG_NONE, &e, D3D12_RESOURCE_STATE_COMMON, NULL, &IID_ID3D12Resource, (void **)&t)); TRY(C(dev, CreateDescriptorHeap, &q, &IID_ID3D12DescriptorHeap, (void **)&h)); TRY(C(dev, CreateFence, (UINT64)k, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f)); if (b) { C(b, Map, 0, NULL, (void **)&m); if (m) { m[0] = (UINT)(j->i * 1000 + k); if (m[0] != (UINT)(j->i * 1000 + k) || m[100] != 0) InterlockedIncrement(&bad_); } else InterlockedIncrement(&bad_); } if (h && t) { UINT i; for (i = 0; i < 64; i++) C(dev, CreateShaderResourceView, t, NULL, cpu_at(h, i)); } if (f && C0(f, GetCompletedValue) != (UINT64)k) InterlockedIncrement(&bad_); REL(b); REL(t); REL(h); REL(f); } return 0;
}
static void s_create(void) { ULONG n; if (!gpu_init()) return; n = refs(dev); P_NUM("joined", run_all(create)); P_NUM("errors", bad_); P_NUM("device refs back", refs(dev) == n); P_HR("removed", C0(dev, GetDeviceRemovedReason)); }
static ID3D12PipelineState *keep_[NT][6];
static DWORD WINAPI compile(LPVOID p) { // dịch shader và tạo pipeline song song: cách game nạp màn
    Job *j = (Job *)p; int k; WaitForSingleObject(go_, 5000); for (k = 0; k < 6; k++) { char s[256]; ID3D12PipelineState *q; sprintf(s, "RWByteAddressBuffer o : register(u0); [numthreads(1,1,1)] void main() { uint x; o.InterlockedAdd(%d, %d, x); }", j->i * 4, k + 1); q = cs_new(rc_, s, "cs_5_0"); if (!q) { InterlockedIncrement(&bad_); continue; } C(j->l, SetComputeRootSignature, rc_); C(j->l, SetPipelineState, q); C(j->l, SetComputeRootUnorderedAccessView, 0, C0(u_, GetGPUVirtualAddress)); C(j->l, Dispatch, 1, 1, 1); { D3D12_RESOURCE_BARRIER b; memset(&b, 0, sizeof b); b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; C(j->l, ResourceBarrier, 1, &b); } /* giữ tới khi GPU xong */ keep_[j->i][k] = q; } TRY(C0(j->l, Close)); return 0;
}
static void s_compile(void) { D3D12_ROOT_PARAMETER p = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); ID3D12CommandList *l[NT]; UINT o[NT]; int i, k; if (!gpu_init()) return; rc_ = root_new(&p, 1, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); u_ = buf_new(D3D12_HEAP_TYPE_DEFAULT, 64, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); lists(D3D12_COMMAND_LIST_TYPE_DIRECT); if (!rc_ || !u_) return; P_NUM("joined", run_all(compile)); P_NUM("errors", bad_); for (i = 0; i < NT; i++) l[i] = (ID3D12CommandList *)job_[i].l; C(queue, ExecuteCommandLists, NT, l); P_NUM("wait", queue_wait(queue)); buf_read(u_, D3D12_RESOURCE_STATE_COMMON, o, sizeof o); P_HEX("sums", o, sizeof o); for (i = 0; i < NT; i++) for (k = 0; k < 6; k++) REL(keep_[i][k]); REL(rc_); REL(u_); }
static DWORD WINAPI submit(LPVOID p) { // nhiều luồng nộp vào chung một hàng đợi, mỗi luồng một fence
    Job *j = (Job *)p; ID3D12Fence *f = NULL; HANDLE e = CreateEventW(NULL, FALSE, FALSE, NULL); int k; ID3D12CommandList *l = (ID3D12CommandList *)j->l; WaitForSingleObject(go_, 5000); TRY(C(dev, CreateFence, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void **)&f)); if (!f) return 0; for (k = 1; k <= 40; k++) { if (k > 1) { TRY(C0(j->a, Reset)); TRY(C(j->l, Reset, j->a, NULL)); } C(j->l, SetComputeRootSignature, rc_); C(j->l, SetPipelineState, cs_); C(j->l, SetComputeRootUnorderedAccessView, 0, C0(u_, GetGPUVirtualAddress)); C(j->l, Dispatch, 1, 1, 1); TRY(C0(j->l, Close)); C(queue, ExecuteCommandLists, 1, &l); TRY(C(queue, Signal, f, k)); TRY(C(f, SetEventOnCompletion, k, e)); if (WaitForSingleObject(e, 5000)) InterlockedIncrement(&bad_); if (C0(f, GetCompletedValue) < (UINT64)k) InterlockedIncrement(&bad_); } C0(f, Release); CloseHandle(e); return 0;
}
static void s_submit(void) { D3D12_ROOT_PARAMETER p = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); UINT o[4]; if (!gpu_init()) return; rc_ = root_new(&p, 1, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); cs_ = cs_new(rc_, "RWByteAddressBuffer o : register(u0); [numthreads(4,1,1)] void main() { uint x; o.InterlockedAdd(0, 1, x); }", "cs_5_0"); u_ = buf_new(D3D12_HEAP_TYPE_DEFAULT, 64, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); lists(D3D12_COMMAND_LIST_TYPE_DIRECT); if (!rc_ || !cs_ || !u_) return; P_NUM("joined", run_all(submit)); P_NUM("errors", bad_); buf_read(u_, D3D12_RESOURCE_STATE_COMMON, o, 16); P_NUM("dispatches", o[0]); REL(rc_); REL(cs_); REL(u_); }
static DWORD WINAPI descs(LPVOID p) { Job *j = (Job *)p; int k; WaitForSingleObject(go_, 5000); for (k = 0; k < 400; k++) { D3D12_SHADER_RESOURCE_VIEW_DESC d; memset(&d, 0, sizeof d); d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER; d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; d.Buffer.FirstElement = (k * 7 + j->i) % 64; d.Buffer.NumElements = 1; d.Buffer.StructureByteStride = 4; if (k == 399) d.Buffer.FirstElement = j->i + 1; C(dev, CreateShaderResourceView, u_, &d, cpu_at(v_, NT + j->i)); C(dev, CopyDescriptorsSimple, 1, cpu_at(h_, j->i), cpu_at(v_, NT + j->i), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); } return 0; }
static void s_descriptors(void) { D3D12_DESCRIPTOR_RANGE r = dr(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, NT, 0); D3D12_ROOT_PARAMETER p[2]; UINT data[64], o[NT], i; ID3D12Resource *u; if (!gpu_init()) return; for (i = 0; i < 64; i++) data[i] = i * 11; p[0] = rp_addr(D3D12_ROOT_PARAMETER_TYPE_UAV, 0); p[1] = rp_table(&r, 1); rc_ = root_new(p, 2, NULL, 0, D3D12_ROOT_SIGNATURE_FLAG_NONE); cs_ = cs_new(rc_, "RWByteAddressBuffer o : register(u0); StructuredBuffer<uint> t[6] : register(t0); [numthreads(1,1,1)] void main() { [unroll] for (uint i = 0; i < 6; i++) o.Store(i * 4, t[i][0]); }", "cs_5_1"); u_ = upload_new(data, sizeof data); h_ = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, NT, 1); v_ = heap_new(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, NT * 2, 0); u = buf_new(D3D12_HEAP_TYPE_DEFAULT, 64, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); if (!rc_ || !cs_ || !u_ || !h_ || !v_ || !u) return; P_NUM("joined", run_all(descs)); C(cl, SetDescriptorHeaps, 1, &h_); C(cl, SetComputeRootSignature, rc_); C(cl, SetPipelineState, cs_); C(cl, SetComputeRootUnorderedAccessView, 0, C0(u, GetGPUVirtualAddress)); C(cl, SetComputeRootDescriptorTable, 1, gpu_at(h_, 0)); C(cl, Dispatch, 1, 1, 1); buf_read(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, o, sizeof o); P_HEX("values", o, sizeof o); REL(rc_); REL(cs_); REL(u_); REL(h_); REL(v_); REL(u); }
PROBE_MAIN({ "record", s_record }, { "create", s_create }, { "compile", s_compile }, { "submit", s_submit }, { "descriptors", s_descriptors })
