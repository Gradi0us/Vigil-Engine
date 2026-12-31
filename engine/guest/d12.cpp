// Tự kiểm Direct3D 12: mọi kết quả đọc ngược về CPU rồi so số. Chạy được cả trên Windows thật, trừ phần xem mã lỗi của shader không ký.
// d12.exe        in từng mục, dòng cuối là tổng. Mã thoát 0 nếu không mục nào sai.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include "d3d_dxbc.h"

static int good, bad;
static void check(bool ok, const char *fmt, ...) { va_list a; va_start(a, fmt); ok ? good++ : bad++; printf(ok ? "  đạt " : "  SAI "); vprintf(fmt, a); printf("\n"); va_end(a); fflush(stdout); }
static bool must(HRESULT r, const char *what) { if (FAILED(r)) { bad++; printf("  SAI %s: %08lx\n", what, (unsigned long)r); fflush(stdout); return false; } return true; }
#define OK(x) must((x), #x)
#define ID(T, p) __uuidof(T), (void **)(p)
static ID3D12Device *dev; static ID3D12CommandQueue *queue, *queue2; static ID3D12CommandAllocator *al; static ID3D12GraphicsCommandList *list; static ID3D12Fence *fence; static HANDLE event; static UINT64 mark;
static ID3D12DescriptorHeap *views, *samps, *rtvs, *dsvs, *cpu; static UINT vstep, rstep; static D3D12_CPU_DESCRIPTOR_HANDLE vc, rc, dc, cc; static D3D12_GPU_DESCRIPTOR_HANDLE vg;

static D3D12_RESOURCE_DESC bufdesc(UINT64 n, D3D12_RESOURCE_FLAGS f = D3D12_RESOURCE_FLAG_NONE) { D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = n; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags = f; return d; }
static D3D12_RESOURCE_DESC texdesc(UINT w, UINT h, DXGI_FORMAT f, D3D12_RESOURCE_FLAGS fl = D3D12_RESOURCE_FLAG_NONE, UINT layers = 1, UINT mips = 1, UINT samples = 1) { D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = (UINT16)layers; d.MipLevels = (UINT16)mips; d.Format = f; d.SampleDesc.Count = samples; d.Flags = fl; return d; }
static ID3D12Resource *make(const D3D12_RESOURCE_DESC &d, D3D12_HEAP_TYPE t, D3D12_RESOURCE_STATES s, const D3D12_CLEAR_VALUE *cv = NULL) { D3D12_HEAP_PROPERTIES h = {}; h.Type = t; ID3D12Resource *r = NULL; OK(dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, s, cv, ID(ID3D12Resource, &r))); return r; }
static ID3D12Resource *upload(const void *p, UINT64 n) { ID3D12Resource *r = make(bufdesc(n), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ); void *m; if (r && p && OK(r->Map(0, NULL, &m))) { memcpy(m, p, (size_t)n); r->Unmap(0, NULL); } return r; }
static ID3D12Resource *readback(UINT64 n) { return make(bufdesc(n), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST); }
static void barrier(ID3D12Resource *r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER x = {}; x.Transition.pResource = r; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; x.Transition.StateBefore = a; x.Transition.StateAfter = b; list->ResourceBarrier(1, &x); }
static void wait(UINT64 v) { if (fence->GetCompletedValue() < v) { fence->SetEventOnCompletion(v, event); if (WaitForSingleObject(event, 90000)) { printf("SAI: chờ GPU quá 90 giây\n"); fflush(stdout); ExitProcess(2); } } }
static void run(void) { OK(list->Close()); ID3D12CommandList *l = list; queue->ExecuteCommandLists(1, &l); queue->Signal(fence, ++mark); wait(mark); al->Reset(); OK(list->Reset(al, NULL)); }
static D3D12_CPU_DESCRIPTOR_HANDLE vat(UINT k) { return { vc.ptr + (SIZE_T)k * vstep }; }
static D3D12_GPU_DESCRIPTOR_HANDLE gat(UINT k) { return { vg.ptr + (UINT64)k * vstep }; }
static D3D12_CPU_DESCRIPTOR_HANDLE rat(UINT k) { return { rc.ptr + (SIZE_T)k * rstep }; }
static ID3D12DescriptorHeap *heap(D3D12_DESCRIPTOR_HEAP_TYPE t, UINT n, bool vis) { D3D12_DESCRIPTOR_HEAP_DESC d = { t, n, vis ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 }; ID3D12DescriptorHeap *h = NULL; OK(dev->CreateDescriptorHeap(&d, ID(ID3D12DescriptorHeap, &h))); return h; }
static void tex_out(ID3D12Resource *t, UINT sub, ID3D12Resource *b, UINT64 off, UINT w, UINT h, UINT pitch, DXGI_FORMAT f) { D3D12_TEXTURE_COPY_LOCATION s = {}, d = {}; s.pResource = t; s.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; s.SubresourceIndex = sub; d.pResource = b; d.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; d.PlacedFootprint.Offset = off; d.PlacedFootprint.Footprint = { f, w, h, 1, pitch }; list->CopyTextureRegion(&d, 0, 0, 0, &s, NULL); }
static UINT word(ID3D12Resource *b, UINT i) { UINT *m = NULL, v = 0xdeadbeef; if (SUCCEEDED(b->Map(0, NULL, (void **)&m)) && m) { v = m[i]; b->Unmap(0, NULL); } return v; }
static bool near8(UINT a, UINT b) { for (int k = 0; k < 32; k += 8) if (abs((int)(a >> k & 255) - (int)(b >> k & 255)) > 1) return false; return true; }

// ---- shader ----
enum { LD_RAW = 165, ST_RAW = 166, ISHL = 41, IMUL_ = 38, LD = 45 };
static Op uav(UINT r) { return Op{ { UAV << 12 | 1u << 20, r }, 2 }; }
static Op uavd(UINT r, UINT mask) { return Op{ { 2 | mask << 4 | UAV << 12 | 1u << 20, r }, 2 }; }
static Op res(UINT r) { return Op{ { RESOURCE << 12 | 1u << 20, r }, 2 }; }
static const Sig in2[2] = { { "POSITION", 0, 0, 3, 0, XYZW, XYZW }, { "COLOR", 0, 0, 3, 1, XYZW, XYZW } };
static std::vector<BYTE> vs_pass(void) { Code c; op(c, 106 | 1 << 11, {}); op(c, 95, { dst(VREG, 0, XYZW) }); op(c, 95, { dst(VREG, 1, XYZW) }); op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 101, { dst(OUTPUT, 1, XYZW) }); op(c, MOV, { dst(OUTPUT, 0, XYZW), srcr(VREG, 0, ALL) }); op(c, MOV, { dst(OUTPUT, 1, XYZW), srcr(VREG, 1, ALL) }); op(c, RET, {}); return dxbc(1, { in2[0], in2[1] }, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 }, { "COLOR", 0, 0, 3, 1, XYZW, 0 } }, c); }
static std::vector<BYTE> ps_make(const Code &body) { Code c; op(c, 106 | 1 << 11, {}); c.insert(c.end(), body.begin(), body.end()); return dxbc(0, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 }, { "COLOR", 0, 0, 3, 1, XYZW, XYZW } }, { { "SV_Target", 0, 0, 3, 0, XYZW, 0 } }, c); }
static void ps_io(Code &c) { op(c, 98 | 2 << 11, { dst(VREG, 1, XYZW) }); op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, 104, {}, { 2 }); }
static std::vector<BYTE> ps_color(void) { Code c; ps_io(c); op(c, MOV, { dst(OUTPUT, 0, XYZW), srcr(VREG, 1, ALL) }); op(c, RET, {}); return ps_make(c); }
static std::vector<BYTE> ps_cb(void) { // b0 + b1 + b2, mỗi cái một vec4
    Code c; for (UINT k = 0; k < 3; k++) op(c, 89, { cbuf(k, 2, ALL) }); ps_io(c); op(c, ADD, { dst(TEMP, 0, XYZW), cbuf(0, 0, ALL), cbuf(1, 1, ALL) }); op(c, ADD, { dst(OUTPUT, 0, XYZW), srcr(TEMP, 0, ALL), cbuf(2, 0, ALL) }); op(c, RET, {}); return ps_make(c); }
static std::vector<BYTE> ps_tex(void) { Code c; op(c, 90, { samp(0) }); op(c, 88 | 3 << 11, { res(0) }, { 0x5555 }); op(c, 88 | 3 << 11, { res(1) }, { 0x5555 }); ps_io(c); // t0 * nửa trái, t1 ở kênh xanh lam
    op(c, SAMPLE, { dst(TEMP, 0, XYZW), srcr(VREG, 1, swz(0, 1, 0, 0)), srcr(RESOURCE, 0, ALL), samp(0) }); op(c, SAMPLE, { dst(TEMP, 1, XYZW), srcr(VREG, 1, swz(0, 1, 0, 0)), srcr(RESOURCE, 1, ALL), samp(0) });
    op(c, MOV, { dst(OUTPUT, 0, X | Y | W), srcr(TEMP, 0, ALL) }); op(c, MOV, { dst(OUTPUT, 0, Z), srcr(TEMP, 1, ALL) }); op(c, RET, {}); return ps_make(c); }
static std::vector<BYTE> cs_make(const Code &body, UINT n) { Code c; op(c, 106 | 1 << 11, {}); c.insert(c.begin() + 1, 0); c.erase(c.begin() + 1); Code d = c; (void)n; d.insert(d.end(), body.begin(), body.end()); return dxbc(5, {}, {}, d); }
static void cs_head(Code &c, UINT n) { op(c, 95, { Op{ { 2 | XYZ << 4 | THREAD_ID << 12 }, 1 } }); op(c, 104, {}, { 2 }); op(c, 155, {}, { n, 1, 1 }); }
static std::vector<BYTE> cs_raw(void) { // u0[id] = t0[id] * b0.x + id   (byte address buffer)
    Code c; op(c, 89, { cbuf(0, 1, ALL) }); op(c, 161, { res(0) }); op(c, 157, { uav(0) }); cs_head(c, 16);
    op(c, ISHL, { dst(TEMP, 0, X), tid(0), immu(2, 2, 2, 2) }); op(c, LD_RAW, { dst(TEMP, 0, Y), srcr(TEMP, 0, 0), srcr(RESOURCE, 0, 0) });
    op(c, 35, { dst(TEMP, 0, Y), srcr(TEMP, 0, swz(1, 1, 1, 1)), cbuf(0, 0, 0), tid(0) }); op(c, ST_RAW, { uavd(0, X), srcr(TEMP, 0, 0), srcr(TEMP, 0, swz(1, 1, 1, 1)) }); op(c, RET, {}); return cs_make(c, 16); }
static std::vector<BYTE> cs_typed(void) { // RWBuffer<uint> u0: u0[id] = id ^ 0x55
    Code c; op(c, 156 | 1 << 11, { uav(0) }, { 0x4444 }); cs_head(c, 16); op(c, XOR, { dst(TEMP, 0, X), tid(0), immu(0x55, 0x55, 0x55, 0x55) }); op(c, STORE_UAV_TYPED, { uavd(0, XYZW), tid(0), srcr(TEMP, 0, 0) }); op(c, RET, {}); return cs_make(c, 16); }

struct Vert { float p[4], c[4]; };
static ID3D12RootSignature *root_make(UINT np, const D3D12_ROOT_PARAMETER *p, UINT ns = 0, const D3D12_STATIC_SAMPLER_DESC *s = NULL) { D3D12_ROOT_SIGNATURE_DESC d = { np, p, ns, s, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT }; ID3DBlob *b = NULL, *e = NULL; ID3D12RootSignature *r = NULL; if (OK(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e))) { OK(dev->CreateRootSignature(0, b->GetBufferPointer(), b->GetBufferSize(), ID(ID3D12RootSignature, &r))); b->Release(); } return r; }
static D3D12_ROOT_PARAMETER par(D3D12_ROOT_PARAMETER_TYPE t, UINT reg, UINT n = 0) { D3D12_ROOT_PARAMETER p = {}; p.ParameterType = t; if (t == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS) p.Constants = { reg, 0, n }; else p.Descriptor = { reg, 0 }; return p; }
static D3D12_ROOT_PARAMETER table(const D3D12_DESCRIPTOR_RANGE *r, UINT n = 1) { D3D12_ROOT_PARAMETER p = {}; p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p.DescriptorTable = { n, r }; return p; }
static ID3D12PipelineState *pso_make(ID3D12RootSignature *r, const std::vector<BYTE> &ps, bool depth = false, UINT samples = 1, D3D12_CULL_MODE cull = D3D12_CULL_MODE_NONE, bool blend = false, const std::vector<BYTE> *vertex = NULL) {
    static std::vector<BYTE> vs = vs_pass(); static const D3D12_INPUT_ELEMENT_DESC el[2] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 } };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {}; d.pRootSignature = r; d.VS = { vs.data(), vs.size() }; d.PS = { ps.data(), ps.size() }; d.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; d.SampleMask = ~0u; d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = cull; d.RasterizerState.DepthClipEnable = TRUE; d.InputLayout = { el, 2 }; d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = samples;
    if (vertex) {
        d.VS = { vertex->data(),vertex->size() }; d.InputLayout = {};
        if (depth && ps.empty()) { d.PS = {}; d.NumRenderTargets = 0; d.RTVFormats[0] = DXGI_FORMAT_UNKNOWN; }
    }
    if (blend) d.BlendState.RenderTarget[0] = { TRUE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ONE, D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, 15 };
    if (depth) { d.DSVFormat = DXGI_FORMAT_D32_FLOAT; d.DepthStencilState.DepthEnable = TRUE; d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL; d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS; } ID3D12PipelineState *p = NULL; OK(dev->CreateGraphicsPipelineState(&d, ID(ID3D12PipelineState, &p))); return p;
}
static ID3D12PipelineState *cs_pso(ID3D12RootSignature *r, const std::vector<BYTE> &cs) { D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = r; d.CS = { cs.data(), cs.size() }; ID3D12PipelineState *p = NULL; OK(dev->CreateComputePipelineState(&d, ID(ID3D12PipelineState, &p))); return p; }

enum { W_ = 64, PITCH = 256 };
static ID3D12Resource *rt, *back; static D3D12_VERTEX_BUFFER_VIEW vbv; static ID3D12Resource *vb;
static void target(const D3D12_CPU_DESCRIPTOR_HANDLE *ds = NULL, UINT k = 0) { D3D12_CPU_DESCRIPTOR_HANDLE h = rat(k); list->OMSetRenderTargets(1, &h, FALSE, ds); D3D12_VIEWPORT v = { 0, 0, W_, W_, 0, 1 }; D3D12_RECT s = { 0, 0, W_, W_ }; list->RSSetViewports(1, &v); list->RSSetScissorRects(1, &s); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->IASetVertexBuffers(0, 1, &vbv); }
static void clear(float r, float g, float b, float a, UINT k = 0) { const float c[4] = { r, g, b, a }; list->ClearRenderTargetView(rat(k), c, 0, NULL); }
static void grab(void) { barrier(rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); tex_out(rt, 0, back, 0, W_, W_, PITCH, DXGI_FORMAT_R8G8B8A8_UNORM); barrier(rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET); run(); }
static UINT px(UINT x, UINT y) { return word(back, y * W_ + x); }
static void color(const char *what, UINT got, UINT need) { check(near8(got, need), "%s: %08x cần %08x", what, got, need); }

static void t_device(void) {
    printf("Thiết bị\n"); check(D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), NULL) == S_FALSE, "dò bằng ppDevice NULL trả S_FALSE"); ID3D12Device *d2 = NULL; check(SUCCEEDED(D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, ID(ID3D12Device, &d2))) && d2 == dev, "tạo lần hai ra cùng thiết bị"); if (d2) d2->Release();
    static const struct { const char *n; GUID g; } id[] = { { "ID3D12Device2", { 0x30baa41e, 0xb15b, 0x475c, { 0xa0, 0xbb, 0x1a, 0xf5, 0xc5, 0xb6, 0x43, 0x28 } } }, { "ID3D12Device4", { 0xe865df17, 0xa9ee, 0x46f9, { 0xa4, 0x63, 0x30, 0x98, 0x31, 0x5a, 0xa2, 0xe5 } } }, { "ID3D12Device5", { 0x8b4f173b, 0x2fea, 0x4b80, { 0x8f, 0x58, 0x43, 0x07, 0x19, 0x1a, 0xb9, 0x5d } } }, { "ID3D12Device8", { 0x9218e6bb, 0xf944, 0x4f7e, { 0xa7, 0x5c, 0xb1, 0xb2, 0xc7, 0xb7, 0x01, 0xf3 } } } };
    for (auto &i : id) { IUnknown *u = NULL; HRESULT r = dev->QueryInterface(i.g, (void **)&u); check(SUCCEEDED(r) && u, "%s", i.n); if (u) u->Release(); }
    static const struct { const char *n; GUID g; } lid[] = { { "ID3D12GraphicsCommandList3", { 0x6fda83a7, 0xb84c, 0x4e38, { 0x9a, 0xc8, 0xc7, 0xbd, 0x22, 0x01, 0x6b, 0x3d } } }, { "ID3D12GraphicsCommandList4", { 0x8754318e, 0xd3a9, 0x4541, { 0x98, 0xcf, 0x64, 0x5b, 0x50, 0xdc, 0x48, 0x74 } } }, { "ID3D12GraphicsCommandList5", { 0x55050859, 0x4024, 0x474c, { 0x87, 0xf5, 0x64, 0x72, 0xea, 0xee, 0x44, 0xea } } }, { "ID3D12GraphicsCommandList6", { 0xc3827890, 0xe548, 0x4cfa, { 0x96, 0xcf, 0x56, 0x89, 0xa9, 0x37, 0x0f, 0x80 } } } };
    for (auto &i : lid) { IUnknown *u = NULL; HRESULT r = list->QueryInterface(i.g, (void **)&u); check(SUCCEEDED(r) && u, "%s", i.n); if (u) u->Release(); }
    D3D12_FEATURE_DATA_D3D12_OPTIONS o = {}; check(SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o))) && o.ResourceBindingTier >= 1, "tầng gắn tài nguyên %d", o.ResourceBindingTier); check(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, 8) == E_INVALIDARG, "cỡ sai thì E_INVALIDARG");
    D3D12_FEATURE_DATA_ROOT_SIGNATURE rs = { D3D_ROOT_SIGNATURE_VERSION_1_1 }; check(SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_ROOT_SIGNATURE, &rs, sizeof(rs))) && rs.HighestVersion == D3D_ROOT_SIGNATURE_VERSION_1_1, "root signature 1.1");
    D3D12_FEATURE_DATA_FORMAT_SUPPORT f = { DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_FORMAT_SUPPORT1_NONE, D3D12_FORMAT_SUPPORT2_NONE }; dev->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &f, sizeof(f)); UINT need = D3D12_FORMAT_SUPPORT1_TEXTURE2D | D3D12_FORMAT_SUPPORT1_RENDER_TARGET | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE | D3D12_FORMAT_SUPPORT1_BLENDABLE; check((f.Support1 & need) == need, "RGBA8 vẽ, lấy mẫu, trộn được");
    D3D12_FEATURE_DATA_FORMAT_INFO fi = { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, 0 }; dev->CheckFeatureSupport(D3D12_FEATURE_FORMAT_INFO, &fi, sizeof(fi)); check(fi.PlaneCount == 2, "D32S8 có 2 mặt phẳng: %d", fi.PlaneCount);
    dev->SetName(L"thiết bị"); BYTE pd[4] = { 1, 2, 3, 4 }, pq[4] = {}; UINT n = 4; static const GUID mine = { 1, 2, 3, { 4 } }; fence->SetPrivateData(mine, 4, pd); check(SUCCEEDED(fence->GetPrivateData(mine, &n, pq)) && n == 4 && !memcmp(pd, pq, 4), "dữ liệu riêng"); ID3D12Device *own = NULL; fence->GetDevice(ID(ID3D12Device, &own)); check(own == dev, "GetDevice"); if (own) own->Release();
    D3D12_RESOURCE_DESC b = bufdesc(100); D3D12_RESOURCE_ALLOCATION_INFO ai = dev->GetResourceAllocationInfo(0, 1, &b); check(ai.SizeInBytes == 65536 && ai.Alignment == 65536, "buffer 100 byte chiếm 64 KB");
}
static void t_root(void) {
    printf("Root signature\n"); D3D12_DESCRIPTOR_RANGE r[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 2, 1, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, UINT_MAX, 0, 0, 7 } }; D3D12_ROOT_PARAMETER p[3] = { table(r, 2), par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 5, 9), par(D3D12_ROOT_PARAMETER_TYPE_SRV, 6) }; p[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC s = {}; s.Filter = D3D12_FILTER_ANISOTROPIC; s.MaxAnisotropy = 7; s.MaxLOD = 3.5f; s.ShaderRegister = 4; s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; D3D12_ROOT_SIGNATURE_DESC d = { 3, p, 1, &s, D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS }; ID3DBlob *b = NULL, *e = NULL; if (!OK(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &b, &e))) return;
    ID3D12RootSignatureDeserializer *q = NULL; if (OK(D3D12CreateRootSignatureDeserializer(b->GetBufferPointer(), b->GetBufferSize(), ID(ID3D12RootSignatureDeserializer, &q)))) { const D3D12_ROOT_SIGNATURE_DESC *g = q->GetRootSignatureDesc();
        check(g->NumParameters == 3 && g->NumStaticSamplers == 1 && g->Flags == d.Flags, "đọc lại: 3 tham số, 1 sampler, cờ"); check(g->pParameters[0].DescriptorTable.NumDescriptorRanges == 2 && !memcmp(g->pParameters[0].DescriptorTable.pDescriptorRanges, r, sizeof(r)), "đọc lại: các dải"); check(g->pParameters[1].Constants.Num32BitValues == 9 && g->pParameters[1].Constants.ShaderRegister == 5 && g->pParameters[2].ShaderVisibility == D3D12_SHADER_VISIBILITY_PIXEL && g->pParameters[2].Descriptor.ShaderRegister == 6, "đọc lại: hằng và SRV gốc"); check(!memcmp(g->pStaticSamplers, &s, sizeof(s)), "đọc lại: static sampler"); q->Release(); }
    D3D12_DESCRIPTOR_RANGE1 r1 = { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 4, 1, 2, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_STATIC, 0 }; D3D12_ROOT_PARAMETER1 p1[2] = {}; p1[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p1[0].DescriptorTable = { 1, &r1 }; p1[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; p1[1].Descriptor = { 3, 0, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE };
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC vd = {}; vd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1; vd.Desc_1_1 = { 2, p1, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_NONE }; ID3DBlob *b1 = NULL; if (OK(D3D12SerializeVersionedRootSignature(&vd, &b1, &e))) { ID3D12VersionedRootSignatureDeserializer *v = NULL; if (OK(D3D12CreateVersionedRootSignatureDeserializer(b1->GetBufferPointer(), b1->GetBufferSize(), ID(ID3D12VersionedRootSignatureDeserializer, &v)))) {
        const D3D12_VERSIONED_ROOT_SIGNATURE_DESC *x = v->GetUnconvertedRootSignatureDesc(), *y = NULL; check(x->Version == D3D_ROOT_SIGNATURE_VERSION_1_1 && x->Desc_1_1.NumParameters == 2 && !memcmp(x->Desc_1_1.pParameters[0].DescriptorTable.pDescriptorRanges, &r1, sizeof(r1)) && x->Desc_1_1.pParameters[1].Descriptor.Flags == D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE, "bản 1.1 đọc lại"); check(SUCCEEDED(v->GetRootSignatureDescAtVersion(D3D_ROOT_SIGNATURE_VERSION_1_0, &y)) && y->Desc_1_0.pParameters[0].DescriptorTable.pDescriptorRanges[0].NumDescriptors == 4 && y->Desc_1_0.pParameters[1].Descriptor.ShaderRegister == 3, "đổi 1.1 về 1.0"); v->Release(); } b1->Release(); }
    ID3D12RootSignature *z = NULL; check(dev->CreateRootSignature(0, "rác rác rác rác", 16, ID(ID3D12RootSignature, &z)) == E_INVALIDARG, "blob hỏng thì E_INVALIDARG"); b->Release();
}
struct GpuJob {
    ID3D12GraphicsCommandList *cmd; ID3D12RootSignature *root;
    D3D12_CPU_DESCRIPTOR_HANDLE target; LONG x; HRESULT result;
};
static DWORD WINAPI gpu_record(void *arg) {
    GpuJob *j = (GpuJob *)arg; auto c = j->cmd;
    c->OMSetRenderTargets(1, &j->target, FALSE, NULL);
    c->SetGraphicsRootSignature(j->root);
    c->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->IASetVertexBuffers(0, 1, &vbv);
    D3D12_VIEWPORT vp = { -4, -2, W_, W_, 0, 1 }; c->RSSetViewports(1, &vp);
    D3D12_RECT clip = { j->x, 2, j->x + 6, 16 }; c->RSSetScissorRects(1, &clip);
    c->DrawInstanced(3, 1, 0, 0); j->result = c->Close(); return 0;
}
static void gpu_dump(UINT w = W_, UINT h = W_) {
    UINT *m = NULL; if (!OK(back->Map(0, NULL, (void **)&m))) return;
    for (UINT y = 0; y < h; y++) {
        printf("GPU "); for (UINT x = 0; x < w; x++) printf("%08x", m[y * PITCH / 4 + x]); printf("\n");
    }
    back->Unmap(0, NULL);
}
static void gpu_bytes() {
    D3D12_ROOT_PARAMETER none[1] = {}; auto root = root_make(0, none); auto tri = pso_make(root, ps_color());
    clear(0, 0, 1, 1); run();
    target(); list->SetGraphicsRootSignature(root); list->SetPipelineState(tri);
    D3D12_VIEWPORT vp = { -8, -4, W_, W_, 0, 1 }; list->RSSetViewports(1, &vp);
    D3D12_RECT clips[] = { { 2, 2, 9, 9 }, { 16, 10, 26, 19 } };
    for (auto &clip : clips) { list->RSSetScissorRects(1, &clip); list->DrawInstanced(3, 1, 0, 0); }
    D3D12_RECT part = { 48, 50, 61, 63 }; const float red[] = { 1, 0, 0, 1 };
    list->ClearRenderTargetView(rat(0), red, 1, &part);
    grab(); gpu_dump(); color("đổi scissor", px(17, 11), 0xff00ff00); color("xoá một phần", px(50, 51), 0xff0000ff);
    const auto fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
    const auto render = D3D12_RESOURCE_STATE_RENDER_TARGET, src = D3D12_RESOURCE_STATE_COPY_SOURCE;
    auto array = make(texdesc(128, 128, fmt, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, 2, 2), D3D12_HEAP_TYPE_DEFAULT, render);
    D3D12_RENDER_TARGET_VIEW_DESC rv = {}; rv.Format = fmt; rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
    rv.Texture2DArray = { 1, 1, 1, 0 }; dev->CreateRenderTargetView(array, &rv, rat(2));
    clear(0, 0, 1, 1); clear(1, 0, 0, 1, 2); run();
    // Ba bản nối tiếp và một bản lệch view. Phát riêng lại bản giữa.
    GpuJob jobs[4] = {}; ID3D12CommandAllocator *alloc[4] = {}; ID3D12CommandList *batch[4] = {}; HANDLE threads[4] = {};
    for (int k = 0; k < 4; k++) {
        OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &alloc[k])));
        auto &j = jobs[k]; j.root = root; j.target = rat(k == 3 ? 2 : 0); j.x = k * 8;
        OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc[k], tri, ID(ID3D12GraphicsCommandList, &j.cmd)));
        batch[k] = j.cmd; threads[k] = CreateThread(NULL, 0, gpu_record, &j, 0, NULL);
        if (!threads[k]) gpu_record(&j);
    }
    for (int k = 0; k < 4; k++) {
        if (threads[k]) { WaitForSingleObject(threads[k], INFINITE); CloseHandle(threads[k]); }
        OK(jobs[k].result);
    }
    queue->ExecuteCommandLists(4, batch); grab(); gpu_dump();
    for (UINT k = 0; k < 3; k++) color("nối ba danh sách", px(8*k+1, 4), 0xff00ff00);
    barrier(array, render, src); tex_out(array, 3, back, 0, W_, W_, PITCH, fmt); run(); gpu_dump();
    color("mip mảng khác", px(25, 5), 0xff00ff00);
    clear(0, 0, 1, 1); run(); queue->ExecuteCommandLists(1, batch + 1); grab(); gpu_dump();
    for (int k = 0; k < 4; k++) { jobs[k].cmd->Release(); alloc[k]->Release(); }
    array->Release();
    auto ms = make(texdesc(W_, W_, fmt, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, 1, 1, 4), D3D12_HEAP_TYPE_DEFAULT, render);
    dev->CreateRenderTargetView(ms, NULL, rat(1)); auto mp = pso_make(root, ps_color(), false, 4);
    clear(0, 0, 1, 1, 1); target(NULL, 1); list->SetGraphicsRootSignature(root); list->SetPipelineState(mp); list->DrawInstanced(3, 1, 0, 0);
    barrier(ms, render, D3D12_RESOURCE_STATE_RESOLVE_SOURCE); barrier(rt, render, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    list->ResolveSubresource(rt, 0, ms, 0, fmt); barrier(rt, D3D12_RESOURCE_STATE_RESOLVE_DEST, render);
    grab(); gpu_dump(); ms->Release(); mp->Release(); tri->Release(); root->Release();
    const auto ua = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    for (int k = 0; k < 4; k++) {
        auto b = make(bufdesc(64, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, ua);
        D3D12_UNORDERED_ACCESS_VIEW_DESC u = {}; u.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        u.Format = k == 1 ? DXGI_FORMAT_UNKNOWN : k == 2 ? DXGI_FORMAT_R32_TYPELESS : k == 3 ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32_UINT;
        u.Buffer.NumElements = k == 1 || k == 3 ? 8 : 16; if (k == 1) u.Buffer.StructureByteStride = 8;
        if (k == 2) u.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        dev->CreateUnorderedAccessView(b, NULL, &u, vat(0)); dev->CreateUnorderedAccessView(b, NULL, &u, cc);
        UINT bits[] = { 0x80000000u, 0x7fc01234u, 7, 9 }; list->SetDescriptorHeaps(1, &views);
        list->ClearUnorderedAccessViewUint(gat(0), cc, b, bits, 0, NULL);
        barrier(b, ua, src); list->CopyBufferRegion(back, 0, b, 0, 64); run(); gpu_dump(16, 1); b->Release();
    }
    auto image = make(texdesc(8, 8, fmt, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, ua);
    dev->CreateUnorderedAccessView(image, NULL, NULL, vat(0)); dev->CreateUnorderedAccessView(image, NULL, NULL, cc);
    const float values[] = { 1, 0.5f, 0, 1 }; list->SetDescriptorHeaps(1, &views);
    list->ClearUnorderedAccessViewFloat(gat(0), cc, image, values, 0, NULL);
    barrier(image, ua, src); tex_out(image, 0, back, 0, 8, 8, PITCH, fmt); run(); gpu_dump(8, 8); image->Release();
}
static void t_draw(void) {
    printf("Vẽ\n"); D3D12_ROOT_PARAMETER none[1]; ID3D12RootSignature *r0 = root_make(0, none); ID3D12PipelineState *tri = pso_make(r0, ps_color()), *add = pso_make(r0, ps_color(), false, 1, D3D12_CULL_MODE_NONE, true), *cull = pso_make(r0, ps_color(), false, 1, D3D12_CULL_MODE_BACK);
    clear(0.25f, 0.5f, 0.75f, 1); D3D12_RECT rr = { 8, 8, 16, 16 }; const float red[4] = { 1, 0, 0, 1 }; list->ClearRenderTargetView(rat(0), red, 1, &rr); grab(); color("xóa cả ảnh", px(40, 40), 0xffbf8040); color("xóa một ô", px(10, 10), 0xff0000ff); color("ngoài ô", px(17, 10), 0xffbf8040);
    D3D12_RECT full = { 0, 0, W_, W_ };
    target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(3, 1, 0, 0);
    list->OMSetRenderTargets(0, NULL, FALSE, NULL); list->ClearRenderTargetView(rat(0), red, 1, &full);
    grab(); color("tile: xóa sau đổi đích", px(5, 5), 0xff0000ff); color("tile: góc xa", px(63, 63), 0xff0000ff);
    target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(3, 1, 0, 0);
    list->DiscardResource(rt, NULL); list->ClearRenderTargetView(rat(0), red, 1, &rr);
    grab(); color("tile: ghi sau discard", px(9, 9), 0xff0000ff);
    ID3D12Resource *other = make(texdesc(W_, W_, DXGI_FORMAT_R8G8B8A8_UNORM), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(3, 1, 0, 0);
    barrier(other, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    list->DrawInstanced(3, 1, 3, 0); barrier(rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(other, rt); barrier(other, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    tex_out(other, 0, back, 0, W_, W_, PITCH, DXGI_FORMAT_R8G8B8A8_UNORM);
    barrier(rt, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET); run(); other->Release();
    color("tile: trước rào", px(5, 5), 0xff00ff00); color("tile: sau rào", px(60, 60), 0xff000033);
    clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(3, 1, 0, 0); list->SetPipelineState(add); list->DrawInstanced(3, 1, 3, 0); list->DrawInstanced(3, 1, 3, 0); grab();
    color("tam giác góc trên trái", px(5, 5), 0xff00ff00); color("ngoài tam giác", px(60, 60), 0xff000000 | 0x000066); color("hai lần trộn cộng", px(60, 40), 0xff000066);
    clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(cull); list->DrawInstanced(3, 1, 0, 0); list->DrawInstanced(3, 1, 6, 0); grab(); color("mặt trước thuận kim đồng hồ", px(5, 5), 0xff00ff00); color("mặt sau bị bỏ", px(60, 60), 0xff000000);
    // chỉ số 16 bit có độ lệch
    static const WORD ix[8] = { 9, 9, 9, 0, 1, 2, 9, 9 }; ID3D12Resource *ib = upload(ix, sizeof(ix)); D3D12_INDEX_BUFFER_VIEW iv = { ib->GetGPUVirtualAddress() + 2, 14, DXGI_FORMAT_R16_UINT }; clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->IASetIndexBuffer(&iv); list->DrawIndexedInstanced(3, 1, 2, 0, 0); grab(); color("DrawIndexed", px(5, 5), 0xff00ff00);
    // chiều sâu
    D3D12_CLEAR_VALUE cv = {}; cv.Format = DXGI_FORMAT_D32_FLOAT; cv.DepthStencil.Depth = 0.6f; ID3D12Resource *z = make(texdesc(W_, W_, DXGI_FORMAT_R32_TYPELESS, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv); D3D12_DEPTH_STENCIL_VIEW_DESC zd = {}; zd.Format = DXGI_FORMAT_D32_FLOAT; zd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D; dev->CreateDepthStencilView(z, &zd, dc);
    ID3D12PipelineState *zp = pso_make(r0, ps_color(), true); clear(0, 0, 0, 1); list->ClearDepthStencilView(dc, D3D12_CLEAR_FLAG_DEPTH, 0.6f, 0, 0, NULL); target(&dc); list->SetGraphicsRootSignature(r0); list->SetPipelineState(zp); list->DrawInstanced(3, 1, 0, 0); list->DrawInstanced(3, 1, 9, 0); barrier(z, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE); tex_out(z, 0, back, PITCH * W_, W_, W_, PITCH, DXGI_FORMAT_R32_TYPELESS); grab();
    color("gần hơn thì vẽ", px(5, 5), 0xff00ff00); color("xa hơn thì bỏ", px(60, 60), 0xff000000); float zf; UINT zu = word(back, W_ * W_ + 5 * W_ + 5); memcpy(&zf, &zu, 4); check(fabsf(zf - 0.5f) < 1e-5f, "độ sâu đọc ngược %g", zf);
    // MSAA
    ID3D12Resource *ms = make(texdesc(W_, W_, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, 1, 1, 4), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET); dev->CreateRenderTargetView(ms, NULL, rat(1)); ID3D12PipelineState *mp = pso_make(r0, ps_color(), false, 4); clear(0, 0, 0, 1, 1); target(NULL, 1); list->SetGraphicsRootSignature(r0); list->SetPipelineState(mp); list->DrawInstanced(3, 1, 0, 0);
    barrier(ms, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE); barrier(rt, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_DEST); list->ResolveSubresource(rt, 0, ms, 0, DXGI_FORMAT_R8G8B8A8_UNORM); barrier(rt, D3D12_RESOURCE_STATE_RESOLVE_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET); grab(); color("MSAA trong tam giác", px(5, 5), 0xff00ff00); UINT edge = px(31, 32) >> 8 & 255; check(edge > 0 && edge < 255, "MSAA ở cạnh: %u", edge);
}
static void t_bind(void) {
    printf("Gắn tài nguyên\n"); D3D12_DESCRIPTOR_RANGE cr = { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 2, 0, 1 }; D3D12_ROOT_PARAMETER p[3] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 4), par(D3D12_ROOT_PARAMETER_TYPE_CBV, 1), table(&cr) }; ID3D12RootSignature *r = root_make(3, p); ID3D12PipelineState *s = pso_make(r, ps_cb());
    float b1[256] = {}, k[4] = { 0.2f, 0, 0, 0 }; b1[64 + 4 + 1] = 0.4f; b1[128 + 2] = 0.6f; b1[128 + 3] = 1; ID3D12Resource *cb = upload(b1, sizeof(b1)); D3D12_CONSTANT_BUFFER_VIEW_DESC cd = { cb->GetGPUVirtualAddress() + 512, 256 }; dev->CreateConstantBufferView(&cd, cc); dev->CopyDescriptorsSimple(1, vat(11), cc, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    clear(0, 0, 0, 0); target(); list->SetGraphicsRootSignature(r); list->SetDescriptorHeaps(1, &views); list->SetPipelineState(s); list->SetGraphicsRoot32BitConstants(0, 4, k, 0); list->SetGraphicsRootConstantBufferView(1, cb->GetGPUVirtualAddress() + 256); list->SetGraphicsRootDescriptorTable(2, gat(10)); list->DrawInstanced(3, 1, 0, 0);
    UINT v2; float f = 0.8f; memcpy(&v2, &f, 4); list->SetGraphicsRoot32BitConstant(0, v2, 0); list->DrawInstanced(3, 1, 12, 0); grab(); color("hằng gốc + CBV gốc + bảng", px(5, 5), 0xff996633); color("đổi một hằng gốc giữa hai lần vẽ", px(60, 60), 0xff9966cc);
    // texture qua bảng và static sampler
    UINT t0[4] = { 0xff0000ff, 0xff00ff00, 0xffff0000, 0xffffffff }, up[512] = {}; memcpy(up, t0, 8); memcpy(up + 64, t0 + 2, 8); for (int i = 0; i < 2; i++) up[128 + i] = up[192 + i] = 0xff800000; ID3D12Resource *u = upload(up, sizeof(up)), *tx[2];
    for (int i = 0; i < 2; i++) { tx[i] = make(texdesc(2, 2, DXGI_FORMAT_R8G8B8A8_UNORM), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST); D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = tx[i]; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; b.pResource = u; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint.Offset = (UINT64)i * 512; b.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, 2, 2, 1, 256 }; list->CopyTextureRegion(&a, 0, 0, 0, &b, NULL); barrier(tx[i], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); dev->CreateShaderResourceView(tx[i], NULL, vat(20 + (UINT)i)); }
    D3D12_DESCRIPTOR_RANGE sr = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND }; D3D12_ROOT_PARAMETER q[1] = { table(&sr) }; D3D12_STATIC_SAMPLER_DESC ss = {}; ss.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT; ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; ss.MaxLOD = D3D12_FLOAT32_MAX; ss.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; ID3D12RootSignature *r2 = root_make(1, q, 1, &ss); ID3D12PipelineState *s2 = pso_make(r2, ps_tex());
    clear(0, 0, 0, 0); target(); list->SetGraphicsRootSignature(r2); list->SetDescriptorHeaps(1, &views); list->SetPipelineState(s2); list->SetGraphicsRootDescriptorTable(0, gat(20)); list->DrawInstanced(6, 1, 15, 0); grab(); color("texel (0,0)", px(5, 5), 0xff8000ff); color("texel (1,0)", px(60, 5), 0xff80ff00); color("texel (0,1)", px(5, 60), 0xff800000); color("texel (1,1)", px(60, 60), 0xff80ffff);
    // cùng phép vẽ, sampler nằm trong heap
    D3D12_DESCRIPTOR_RANGE hr = { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0, 3 }; D3D12_ROOT_PARAMETER q3[2] = { table(&sr), table(&hr) }; ID3D12RootSignature *r3 = root_make(2, q3); ID3D12PipelineState *s3 = pso_make(r3, ps_tex()); D3D12_SAMPLER_DESC sd = {}; sd.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT; sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP; sd.MaxLOD = 100; dev->CreateSampler(&sd, { samps->GetCPUDescriptorHandleForHeapStart().ptr + 3 * dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER) });
    ID3D12DescriptorHeap *two[2] = { samps, views }; clear(0, 0, 0, 0); target(); list->SetGraphicsRootSignature(r3); list->SetDescriptorHeaps(2, two); list->SetPipelineState(s3); list->SetGraphicsRootDescriptorTable(0, gat(20)); list->SetGraphicsRootDescriptorTable(1, samps->GetGPUDescriptorHandleForHeapStart()); list->DrawInstanced(6, 1, 15, 0); grab(); color("sampler trong heap", px(60, 5), 0xff80ff00);
}
static void t_compute(void) {
    printf("Compute\n"); D3D12_ROOT_PARAMETER p[3] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 1), par(D3D12_ROOT_PARAMETER_TYPE_SRV, 0), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *r = root_make(3, p); ID3D12PipelineState *s = cs_pso(r, cs_raw()); UINT in[64]; for (UINT i = 0; i < 64; i++) in[i] = i * i + 1; ID3D12Resource *src = upload(in, sizeof(in)), *u = make(bufdesc(512, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), *rb = readback(1024);
    list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRoot32BitConstant(0, 3, 0); list->SetComputeRootShaderResourceView(1, src->GetGPUVirtualAddress()); list->SetComputeRootUnorderedAccessView(2, u->GetGPUVirtualAddress()); list->Dispatch(4, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 512); barrier(u, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); run(); int wrong = 0; for (UINT i = 0; i < 64; i++) wrong += word(rb, i) != in[i] * 3 + i; check(!wrong && word(rb, 100) == 0, "UAV, SRV gốc và hằng gốc: %d ô sai", wrong);
    D3D12_DESCRIPTOR_RANGE ur = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 }; D3D12_ROOT_PARAMETER q[1] = { table(&ur) }; ID3D12RootSignature *r2 = root_make(1, q); ID3D12PipelineState *s2 = cs_pso(r2, cs_typed()); D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {}; ud.Format = DXGI_FORMAT_R32_UINT; ud.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; ud.Buffer.FirstElement = 64; ud.Buffer.NumElements = 32; dev->CreateUnorderedAccessView(u, NULL, &ud, vat(30)); dev->CreateUnorderedAccessView(u, NULL, &ud, cc);
    const UINT cl[4] = { 0xabcd1234, 0, 0, 0 }; list->SetDescriptorHeaps(1, &views); list->ClearUnorderedAccessViewUint(gat(30), cc, u, cl, 0, NULL); D3D12_RESOURCE_BARRIER ub = {}; ub.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; ub.UAV.pResource = u; list->ResourceBarrier(1, &ub); list->SetComputeRootSignature(r2); list->SetPipelineState(s2); list->SetComputeRootDescriptorTable(0, gat(30)); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 512); run();
    wrong = 0; for (UINT i = 0; i < 16; i++) wrong += word(rb, 64 + i) != (i ^ 0x55); check(!wrong, "typed UAV trong bảng, bắt đầu giữa buffer: %d ô sai", wrong); check(word(rb, 64 + 20) == 0xabcd1234 && word(rb, 63) == in[63] * 3 + 63 && word(rb, 96) == 0, "ClearUnorderedAccessViewUint chỉ xóa trong view");
    // UAV ảnh: xóa bằng số thực
    ID3D12Resource *t = make(texdesc(8, 8, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); dev->CreateUnorderedAccessView(t, NULL, NULL, vat(31)); dev->CreateUnorderedAccessView(t, NULL, NULL, cc); const float fc[4] = { 1, 0.5f, 0, 1 }; list->SetDescriptorHeaps(1, &views); list->ClearUnorderedAccessViewFloat(gat(31), cc, t, fc, 0, NULL); barrier(t, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); ID3D12Resource *b8 = readback(2048); tex_out(t, 0, b8, 0, 8, 8, 256, DXGI_FORMAT_R8G8B8A8_UNORM); run(); color("ClearUnorderedAccessViewFloat trên ảnh", word(b8, 64 * 3 + 5), 0xff0080ff);
    // gián tiếp
    D3D12_INDIRECT_ARGUMENT_DESC ia = {}; ia.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH; D3D12_COMMAND_SIGNATURE_DESC sd = { 12, 1, &ia, 0 }; ID3D12CommandSignature *cs = NULL; OK(dev->CreateCommandSignature(&sd, NULL, ID(ID3D12CommandSignature, &cs))); UINT args[4] = { 0, 2, 1, 1 }; ID3D12Resource *ab = upload(args, 16); barrier(u, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRoot32BitConstant(0, 5, 0); list->SetComputeRootShaderResourceView(1, src->GetGPUVirtualAddress()); list->SetComputeRootUnorderedAccessView(2, u->GetGPUVirtualAddress()); list->ExecuteIndirect(cs, 1, ab, 4, NULL, 0); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 512); run(); check(word(rb, 31) == in[31] * 5 + 31 && word(rb, 32) == in[32] * 3 + 32, "ExecuteIndirect Dispatch");
}
static void t_copy(void) {
    printf("Chép và bộ nhớ\n"); D3D12_RESOURCE_DESC d = texdesc(20, 12, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE, 2, 3); D3D12_PLACED_SUBRESOURCE_FOOTPRINT f[6]; UINT rows[6]; UINT64 rs[6], total; dev->GetCopyableFootprints(&d, 0, 6, 0, f, rows, rs, &total);
    check(f[0].Footprint.RowPitch == 256 && f[1].Offset == 12 * 256 && f[1].Footprint.Width == 10 && rows[1] == 6 && rs[1] == 40 && f[2].Offset == 12 * 256 + 6 * 256, "GetCopyableFootprints"); check(total == f[5].Offset + 256 * 2 + 20, "tổng cỡ %u", (UINT)total);
    ID3D12Resource *up = upload(NULL, total), *t = make(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *t2 = make(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *rb = readback(total); BYTE *m; OK(up->Map(0, NULL, (void **)&m)); for (UINT s = 0; s < 6; s++) for (UINT y = 0; y < rows[s]; y++) for (UINT x = 0; x < rs[s] / 4; x++) ((UINT *)(m + f[s].Offset + y * f[s].Footprint.RowPitch))[x] = s << 24 | y << 12 | x; // giữ nguyên map
    for (UINT s = 0; s < 6; s++) { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; a.SubresourceIndex = s; b.pResource = up; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint = f[s]; list->CopyTextureRegion(&a, 0, 0, 0, &b, NULL); }
    barrier(t, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(t2, t); { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t2; b.pResource = t; b.SubresourceIndex = 3; D3D12_BOX bx = { 2, 3, 0, 6, 5, 1 }; list->CopyTextureRegion(&a, 10, 7, 0, &b, &bx); } barrier(t2, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    for (UINT s = 0; s < 6; s++) { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t2; a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; a.SubresourceIndex = s; b.pResource = rb; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint = f[s]; list->CopyTextureRegion(&b, 0, 0, 0, &a, NULL); } run();
    int wrong = 0; BYTE *q; OK(rb->Map(0, NULL, (void **)&q)); for (UINT s = 0; s < 6; s++) for (UINT y = 0; y < rows[s]; y++) for (UINT x = 0; x < rs[s] / 4; x++) { UINT v = ((UINT *)(q + f[s].Offset + y * f[s].Footprint.RowPitch))[x], need = s << 24 | y << 12 | x; if (!s && x >= 10 && x < 14 && y >= 7 && y < 9) need = 3u << 24 | (y - 4) << 12 | (x - 8); wrong += v != need; } check(!wrong, "6 lớp và mip đi qua hai ảnh: %d ô sai", wrong); void *m2; up->Map(0, NULL, &m2); check(m2 == m, "Map lại ra cùng con trỏ");
    // đặt chồng
    D3D12_HEAP_DESC hd = {}; hd.SizeInBytes = 1 << 20; hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT; hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES; ID3D12Heap *hp = NULL; OK(dev->CreateHeap(&hd, ID(ID3D12Heap, &hp))); D3D12_RESOURCE_DESC pd = texdesc(W_, W_, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET); ID3D12Resource *a = NULL, *b = NULL; OK(dev->CreatePlacedResource(hp, 65536, &pd, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL, ID(ID3D12Resource, &a))); OK(dev->CreatePlacedResource(hp, 65536, &pd, D3D12_RESOURCE_STATE_RENDER_TARGET, NULL, ID(ID3D12Resource, &b))); if (!a || !b) return;
    dev->CreateRenderTargetView(a, NULL, rat(2)); dev->CreateRenderTargetView(b, NULL, rat(3)); ID3D12Resource *o = readback(2 * PITCH * W_); clear(1, 0, 0, 1, 2); barrier(a, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); tex_out(a, 0, o, 0, W_, W_, PITCH, DXGI_FORMAT_R8G8B8A8_UNORM);
    D3D12_RESOURCE_BARRIER ab = {}; ab.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING; ab.Aliasing.pResourceBefore = a; ab.Aliasing.pResourceAfter = b; list->ResourceBarrier(1, &ab); list->DiscardResource(b, NULL); clear(0, 0, 1, 1, 3); barrier(b, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE); tex_out(b, 0, o, PITCH * W_, W_, W_, PITCH, DXGI_FORMAT_R8G8B8A8_UNORM); run(); color("ảnh đặt chồng thứ nhất", word(o, 100), 0xff0000ff); color("ảnh đặt chồng thứ hai", word(o, W_ * W_ + 100), 0xffff0000);
    hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS; hd.Properties.Type = D3D12_HEAP_TYPE_UPLOAD; ID3D12Heap *hu = NULL; OK(dev->CreateHeap(&hd, ID(ID3D12Heap, &hu))); D3D12_RESOURCE_DESC bd = bufdesc(65536); ID3D12Resource *b1 = NULL, *b2 = NULL; OK(dev->CreatePlacedResource(hu, 0, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, ID(ID3D12Resource, &b1))); OK(dev->CreatePlacedResource(hu, 65536, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, ID(ID3D12Resource, &b2))); BYTE *x1, *x2; b1->Map(0, NULL, (void **)&x1); b2->Map(0, NULL, (void **)&x2); check(x2 - x1 == 65536, "hai buffer trong một heap UPLOAD cách nhau đúng 64 KB");
    ID3D12Resource *none = NULL; check(FAILED(dev->CreatePlacedResource(hu, 1 << 20, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, NULL, ID(ID3D12Resource, &none))), "đặt ra ngoài heap thì lỗi");
    ID3D12GraphicsCommandList2 *l2 = NULL; if (SUCCEEDED(list->QueryInterface(ID(ID3D12GraphicsCommandList2, &l2)))) { ID3D12Resource *w = make(bufdesc(256), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *wr = readback(256); D3D12_WRITEBUFFERIMMEDIATE_PARAMETER wp[2] = { { w->GetGPUVirtualAddress() + 8, 77 }, { w->GetGPUVirtualAddress() + 12, 88 } }; l2->WriteBufferImmediate(2, wp, NULL); barrier(w, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(wr, 0, w, 0, 256); run(); check(word(wr, 2) == 77 && word(wr, 3) == 88 && word(wr, 1) == 0, "WriteBufferImmediate, và buffer mới toàn số 0"); l2->Release(); }
}
static DWORD WINAPI later(void *p) { Sleep(30); ((ID3D12Fence *)p)->Signal(5); return 0; }
static void t_sync(void) {
    printf("Fence và hàng đợi\n"); ID3D12Fence *f = NULL; OK(dev->CreateFence(3, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &f))); check(f->GetCompletedValue() == 3, "giá trị đầu"); HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL); f->SetEventOnCompletion(5, e); check(WaitForSingleObject(e, 0) == WAIT_TIMEOUT, "chưa tới thì event chưa bật"); f->Signal(4); check(WaitForSingleObject(e, 20) == WAIT_TIMEOUT, "4 chưa đủ cho 5"); CloseHandle(CreateThread(NULL, 0, later, f, 0, NULL)); check(WaitForSingleObject(e, 5000) == WAIT_OBJECT_0 && f->GetCompletedValue() == 5, "Signal từ luồng khác bật event"); f->Signal(1); check(f->GetCompletedValue() == 1, "fence được phép đi lùi"); f->Signal(6); f->SetEventOnCompletion(6, e); check(WaitForSingleObject(e, 0) == WAIT_OBJECT_0, "đã tới thì event bật ngay");
    f->Signal(0); queue->Signal(f, 9); check(SUCCEEDED(f->SetEventOnCompletion(9, NULL)) && f->GetCompletedValue() >= 9, "event NULL: chờ tại chỗ");
    // hàng đợi 1 chờ hàng đợi 2, mà việc của hàng đợi 2 nộp sau
    ID3D12Fence *g = NULL; dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &g)); ID3D12Resource *a = upload("một", 64), *b = make(bufdesc(64), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON), *rb = readback(64); UINT v[16]; for (UINT i = 0; i < 16; i++) v[i] = 0x1000 + i; void *m; a->Map(0, NULL, &m); memcpy(m, v, 64);
    ID3D12CommandAllocator *a2 = NULL; ID3D12GraphicsCommandList *l2 = NULL; OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, ID(ID3D12CommandAllocator, &a2))); OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, a2, NULL, ID(ID3D12GraphicsCommandList, &l2))); l2->CopyBufferRegion(b, 0, a, 0, 64); OK(l2->Close()); list->CopyBufferRegion(rb, 0, b, 0, 64); OK(list->Close());
    queue->Wait(g, 1); ID3D12CommandList *x = list, *y = l2; queue->ExecuteCommandLists(1, &x); queue->Signal(fence, ++mark); Sleep(20); check(fence->GetCompletedValue() < mark, "hàng đợi đang chờ thì chưa chạy"); queue2->ExecuteCommandLists(1, &y); queue2->Signal(g, 1); wait(mark); check(word(rb, 0) == 0x1000 && word(rb, 15) == 0x100f, "hai hàng đợi nối bằng fence"); al->Reset(); list->Reset(al, NULL);
    check(list->Reset(al, NULL) != S_OK, "Reset danh sách đang mở thì lỗi"); UINT64 hz = 0, gt = 0, ct = 0; check(SUCCEEDED(queue->GetTimestampFrequency(&hz)) && hz > 1000, "tần số đồng hồ GPU %u", (UINT)hz); check(SUCCEEDED(queue->GetClockCalibration(&gt, &ct)) && gt && ct, "GetClockCalibration");
}
static void t_more(void) {
    printf("Truy vấn, gián tiếp, bundle\n"); D3D12_ROOT_PARAMETER none[1]; ID3D12RootSignature *r0 = root_make(0, none); ID3D12PipelineState *tri = pso_make(r0, ps_color()); D3D12_QUERY_HEAP_DESC qd = { D3D12_QUERY_HEAP_TYPE_OCCLUSION, 4, 0 }, td = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0 }, sd = { D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS, 1, 0 }; ID3D12QueryHeap *q = NULL, *t = NULL, *ps = NULL; OK(dev->CreateQueryHeap(&qd, ID(ID3D12QueryHeap, &q))); OK(dev->CreateQueryHeap(&td, ID(ID3D12QueryHeap, &t))); HRESULT hs = dev->CreateQueryHeap(&sd, ID(ID3D12QueryHeap, &ps)); if (hs == E_NOTIMPL) printf("  bỏ qua: GPU này không đếm được thống kê pipeline\n"); else OK(hs); ID3D12Resource *rb = readback(1024);
    clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->EndQuery(t, D3D12_QUERY_TYPE_TIMESTAMP, 0); if (ps) list->BeginQuery(ps, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0); list->BeginQuery(q, D3D12_QUERY_TYPE_OCCLUSION, 1); list->DrawInstanced(6, 1, 15, 0); list->EndQuery(q, D3D12_QUERY_TYPE_OCCLUSION, 1); if (ps) list->EndQuery(ps, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0); list->EndQuery(t, D3D12_QUERY_TYPE_TIMESTAMP, 1);
    list->ResolveQueryData(q, D3D12_QUERY_TYPE_OCCLUSION, 1, 1, rb, 0); list->ResolveQueryData(t, D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, rb, 16); if (ps) list->ResolveQueryData(ps, D3D12_QUERY_TYPE_PIPELINE_STATISTICS, 0, 1, rb, 64); run(); UINT64 *m; rb->Map(0, NULL, (void **)&m); check(m[0] == W_ * W_, "đếm điểm ảnh: %u", (UINT)m[0]); check(m[2] && m[3] >= m[2], "mốc giờ tăng"); if (ps) check(m[8] == 6 && m[9] == 2, "thống kê: %u đỉnh, %u tam giác", (UINT)m[8], (UINT)m[9]);
    { // nhiều query trong một pass; query rỗng; query vắt qua lần đổi đích và lần xoá; dùng lại một ô ngay trong danh sách
        D3D12_QUERY_HEAP_DESC hd = { D3D12_QUERY_HEAP_TYPE_OCCLUSION, 100, 0 }; ID3D12QueryHeap *h = NULL; OK(dev->CreateQueryHeap(&hd, ID(ID3D12QueryHeap, &h))); ID3D12Resource *o = readback(2048); const D3D12_QUERY_TYPE OC = D3D12_QUERY_TYPE_OCCLUSION, BO = D3D12_QUERY_TYPE_BINARY_OCCLUSION; const UINT all = W_ * W_;
        for (UINT pass = 0; pass < 2; pass++) { // lần hai: ô còn kết quả cũ
            clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(6, 1, 15, 0);
            list->BeginQuery(h, OC, 0); list->DrawInstanced(6, 1, 15, 0); list->EndQuery(h, OC, 0); list->BeginQuery(h, OC, 1); list->EndQuery(h, OC, 1);
            list->BeginQuery(h, OC, 2); list->SetPipelineState(tri); list->DrawInstanced(6, 1, 15, 0); list->DrawInstanced(6, 1, 15, 0); list->EndQuery(h, OC, 2); list->BeginQuery(h, BO, 3); list->DrawInstanced(6, 1, 15, 0); list->EndQuery(h, BO, 3);
            list->BeginQuery(h, OC, 4); list->DrawInstanced(6, 1, 15, 0); clear(0, 0, 0, 1); target(); list->DrawInstanced(6, 1, 15, 0); list->EndQuery(h, OC, 4); list->ResolveQueryData(h, OC, 0, 5, o, 0);
            list->BeginQuery(h, OC, 0); list->DrawInstanced(6, 2, 15, 0); list->EndQuery(h, OC, 0); list->ResolveQueryData(h, OC, 0, 1, o, 40);
            for (UINT k = 98; k >= 10; k -= 2) { list->BeginQuery(h, OC, k); list->DrawInstanced(6, 1 + (k & 2) / 2, 15, 0); list->EndQuery(h, OC, k); } for (UINT k = 98; k >= 10; k -= 2) list->ResolveQueryData(h, OC, k, 1, o, k * 8);
            list->BeginQuery(h, OC, 98); list->DrawInstanced(6, 3, 15, 0); list->EndQuery(h, OC, 98); list->ResolveQueryData(h, OC, 98, 1, o, 1024); run();
            UINT64 *g; o->Map(0, NULL, (void **)&g); check(g[0] == all, "query trong pass: %u", (UINT)g[0]); check(g[1] == 0, "query rỗng: %u", (UINT)g[1]); check(g[2] == 2 * all, "query hai lệnh vẽ: %u", (UINT)g[2]); check(g[3] != 0, "query có hay không"); check(g[4] == 2 * all, "query vắt qua hai pass: %u", (UINT)g[4]); check(g[5] == 2 * all, "dùng lại ô: %u", (UINT)g[5]); check(g[128] == 3 * all, "dùng lại ô sau khi đầy sổ: %u", (UINT)g[128]);
            UINT bad = 0; for (UINT k = 10; k <= 98; k += 2) bad += g[k] != (1 + (k & 2) / 2) * all; check(!bad, "45 query liền nhau: %u sai", bad); memset(g, 0x5a, 2048); o->Unmap(0, NULL);
        }
        // mốc giờ giữa pass, nhiều hơn chỗ để dành, một ô ghi hai lần: vẫn đủ, không lùi, hình không đổi
        D3D12_QUERY_HEAP_DESC gd = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 80, 0 }; ID3D12QueryHeap *th = NULL; OK(dev->CreateQueryHeap(&gd, ID(ID3D12QueryHeap, &th))); const D3D12_QUERY_TYPE TS = D3D12_QUERY_TYPE_TIMESTAMP;
        clear(0, 0, 1, 1); list->EndQuery(th, TS, 0); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); for (UINT k = 1; k < 80; k++) { list->DrawInstanced(3, 1, 0, 0); list->EndQuery(th, TS, k); } list->EndQuery(th, TS, 79); list->ResolveQueryData(th, TS, 0, 80, o, 0); grab(); color("mốc giờ giữa pass: hình", px(5, 5), 0xff00ff00); color("mốc giờ sau lệnh xoá: hình", px(60, 60), 0xffff0000);
        UINT64 *g; o->Map(0, NULL, (void **)&g); UINT bad = !g[0]; for (UINT k = 1; k < 80; k++) bad += g[k] < g[k - 1]; check(!bad, "80 mốc giờ giữa pass: %u sai", bad); memset(g, 0, 2048); o->Unmap(0, NULL);
        // chép từng mốc về CPU ngay giữa pass, và chép kết quả che khuất trước khi dùng lại ô
        clear(0, 0, 1, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); for (UINT k = 0; k < 80; k++) { list->DrawInstanced(3, 1, 0, 0); list->EndQuery(th, TS, k); list->ResolveQueryData(th, TS, k, 1, o, k * 8); }
        list->BeginQuery(h, OC, 7); list->DrawInstanced(6, 1, 15, 0); list->EndQuery(h, OC, 7); list->ResolveQueryData(h, OC, 7, 1, o, 800); list->BeginQuery(h, OC, 7); list->DrawInstanced(6, 2, 15, 0); list->EndQuery(h, OC, 7); list->ResolveQueryData(h, OC, 7, 1, o, 808); run();
        o->Map(0, NULL, (void **)&g); bad = !g[0]; for (UINT k = 1; k < 80; k++) bad += g[k] < g[k - 1]; check(!bad, "chép mốc giờ giữa pass: %u sai", bad); check(g[100] == all && g[101] == 2 * all, "chép rồi dùng lại ô: %u %u", (UINT)g[100], (UINT)g[101]); memset(g, 0, 2048); o->Unmap(0, NULL);
        ID3D12GraphicsCommandList2 *l2 = NULL; if (SUCCEEDED(list->QueryInterface(ID(ID3D12GraphicsCommandList2, &l2)))) { // dấu báo xong sau từng query; dấu bị kết quả sau đè lên
            const UINT64 va = o->GetGPUVirtualAddress(); clear(0, 0, 1, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); D3D12_WRITEBUFFERIMMEDIATE_PARAMETER w0 = { va + 1600, 5 }; list->DrawInstanced(3, 1, 0, 0); l2->WriteBufferImmediate(1, &w0, NULL);
            for (UINT k = 0; k < 90; k++) { list->BeginQuery(h, OC, k); list->DrawInstanced(6, 1 + k % 3, 15, 0); list->EndQuery(h, OC, k); list->ResolveQueryData(h, OC, k, 1, o, k * 16); D3D12_WRITEBUFFERIMMEDIATE_PARAMETER w = { va + k * 16 + 8, k + 1 }; l2->WriteBufferImmediate(1, &w, NULL); }
            list->ResolveQueryData(h, OC, 1, 1, o, 1600); run(); o->Map(0, NULL, (void **)&g); bad = 0; for (UINT k = 0; k < 90; k++) bad += g[k * 2] != (1 + k % 3) * all || g[k * 2 + 1] != k + 1; check(!bad, "query, chép, ghi dấu giữa pass: %u sai", bad); check(g[200] == 2 * all, "kết quả đè lên dấu cũ: %u", (UINT)g[200]); o->Unmap(0, NULL); l2->Release(); }
        th->Release(); h->Release(); o->Release();
    }
    // ExecuteIndirect có bộ đếm: 3 lệnh trong buffer, bộ đếm chỉ cho 1
    D3D12_INDIRECT_ARGUMENT_DESC ia = {}; ia.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW; D3D12_COMMAND_SIGNATURE_DESC cd = { 16, 1, &ia, 0 }; ID3D12CommandSignature *cs = NULL; OK(dev->CreateCommandSignature(&cd, NULL, ID(ID3D12CommandSignature, &cs))); UINT arg[16] = { 3, 1, 0, 0, 3, 1, 12, 0, 3, 1, 12, 0, 1 }; ID3D12Resource *ab = upload(arg, sizeof(arg)); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->ExecuteIndirect(cs, 3, ab, 0, ab, 48); grab(); color("ExecuteIndirect: lệnh đầu", px(5, 5), 0xff00ff00); color("ExecuteIndirect: bộ đếm chặn phần còn lại", px(60, 60), 0xff000000); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->ExecuteIndirect(cs, 2, ab, 0, NULL, 0); grab(); color("ExecuteIndirect: không bộ đếm, đủ 2 lệnh", px(60, 60), 0xffff00ff);
    // bundle
    ID3D12CommandAllocator *ba = NULL; ID3D12GraphicsCommandList *b = NULL; OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE, ID(ID3D12CommandAllocator, &ba))); OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_BUNDLE, ba, tri, ID(ID3D12GraphicsCommandList, &b))); if (b) { b->SetGraphicsRootSignature(r0); b->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); b->IASetVertexBuffers(0, 1, &vbv); b->DrawInstanced(3, 1, 0, 0); OK(b->Close()); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->ExecuteBundle(b); list->DrawInstanced(3, 1, 12, 0); grab(); color("vẽ trong bundle", px(5, 5), 0xff00ff00); color("trạng thái của bundle còn lại sau đó", px(60, 60), 0xffff00ff); }
    // vị ngữ
    UINT64 pv[2] = { 0, 1 }; ID3D12Resource *pb = upload(pv, 16); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->SetPredication(pb, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); list->DrawInstanced(3, 1, 0, 0); list->SetPredication(pb, 8, D3D12_PREDICATION_OP_EQUAL_ZERO); list->DrawInstanced(3, 1, 12, 0); list->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); grab(); color("vị ngữ chặn", px(5, 5), 0xff000000); color("vị ngữ cho qua", px(60, 60), 0xffff00ff);
    ID3D12PipelineState *hỏng = NULL; std::vector<BYTE> junk(200, 0x5a); memcpy(junk.data(), "DXBC", 4); D3D12_COMPUTE_PIPELINE_STATE_DESC jd = {}; jd.pRootSignature = r0; jd.CS = { junk.data(), junk.size() }; check(FAILED(dev->CreateComputePipelineState(&jd, ID(ID3D12PipelineState, &hỏng))), "shader rác thì lỗi, không sập");
}
// Shader viết bằng HLSL, dịch lúc chạy bằng d3dcompiler_47.dll; không có DLL đó thì bỏ qua cả mục
typedef HRESULT (WINAPI *CompileFn)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static CompileFn compile;
static std::vector<BYTE> hlsl(const char *src, const char *target) { ID3DBlob *b = NULL, *e = NULL; HRESULT r = compile(src, strlen(src), NULL, NULL, NULL, "main", target, 0, 0, &b, &e); std::vector<BYTE> v; if (FAILED(r)) { bad++; printf("  SAI dịch HLSL %s: %s\n", target, e ? (const char *)e->GetBufferPointer() : "?"); } else { v.assign((BYTE *)b->GetBufferPointer(), (BYTE *)b->GetBufferPointer() + b->GetBufferSize()); b->Release(); } return v; }
static void t_hlsl(void) {
    HMODULE h = LoadLibraryA("d3dcompiler_47.dll"); compile = h ? (CompileFn)GetProcAddress(h, "D3DCompile") : NULL; if (!compile) { printf("HLSL: không có d3dcompiler_47.dll, bỏ qua\n"); return; } printf("Shader HLSL\n");
    { // bộ đếm ẩn của structured buffer
        D3D12_DESCRIPTOR_RANGE ur[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 1 } }; D3D12_ROOT_PARAMETER p[1] = { table(ur, 2) }; ID3D12RootSignature *r = root_make(1, p); ID3D12PipelineState *s = cs_pso(r, hlsl("struct E { uint a, b; }; RWStructuredBuffer<E> u : register(u0); StructuredBuffer<E> t : register(t0); [numthreads(16, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { uint k = u.IncrementCounter(); E e; e.a = id.x; e.b = t[id.x].b * 2; u[k] = e; }", "cs_5_0")); if (!s) return;
        UINT in[64]; for (UINT i = 0; i < 64; i++) in[i] = i * 10; ID3D12Resource *src = upload(in, 256), *u = make(bufdesc(8192, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), *rb = readback(8192); D3D12_UNORDERED_ACCESS_VIEW_DESC ud = {}; ud.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; ud.Buffer.FirstElement = 8; ud.Buffer.NumElements = 32; ud.Buffer.StructureByteStride = 8; ud.Buffer.CounterOffsetInBytes = 4096; dev->CreateUnorderedAccessView(u, u, &ud, vat(40));
        D3D12_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.ViewDimension = D3D12_SRV_DIMENSION_BUFFER; sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sd.Buffer.FirstElement = 8; sd.Buffer.NumElements = 16; sd.Buffer.StructureByteStride = 8; dev->CreateShaderResourceView(src, &sd, vat(41)); list->SetDescriptorHeaps(1, &views); list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRootDescriptorTable(0, gat(40)); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 8192); run();
        UINT seen = 0, wrong = 0; for (UINT i = 0; i < 16; i++) { UINT a = word(rb, 16 + 2 * i), b = word(rb, 17 + 2 * i); if (a < 16) seen |= 1u << a; wrong += b != (16 + 2 * a + 1) * 20; } check(word(rb, 1024) == 16 && seen == 0xffff && !wrong, "bộ đếm UAV %u, đủ phần tử %04x, sai %u", word(rb, 1024), seen, wrong);
    }
    { // SV_VertexID không có vertex buffer, dữ liệu theo instance, cbuffer lấy theo chỉ số động
        D3D12_ROOT_PARAMETER p[1] = { par(D3D12_ROOT_PARAMETER_TYPE_CBV, 0) }; ID3D12RootSignature *r = root_make(1, p); std::vector<BYTE> vs = hlsl("struct O { float4 p : SV_Position; nointerpolation uint k : K; }; O main(uint v : SV_VertexID, uint i : SV_InstanceID, float2 at : AT) { O o; float2 q = float2(v & 1, v >> 1); o.p = float4(at + q * float2(1, -1), 0.5, 1); o.k = i; return o; }", "vs_5_0"), ps = hlsl("cbuffer C : register(b0) { float4 c[4]; }; float4 main(float4 p : SV_Position, nointerpolation uint k : K) : SV_Target { return c[k + 1]; }", "ps_5_0"); if (vs.empty() || ps.empty()) return;
        static const D3D12_INPUT_ELEMENT_DESC el = { "AT", 0, DXGI_FORMAT_R32G32_FLOAT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1 }; D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {}; d.pRootSignature = r; d.VS = { vs.data(), vs.size() }; d.PS = { ps.data(), ps.size() }; d.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; d.SampleMask = ~0u; d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; d.RasterizerState.DepthClipEnable = TRUE; d.InputLayout = { &el, 1 }; d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; ID3D12PipelineState *s = NULL; OK(dev->CreateGraphicsPipelineState(&d, ID(ID3D12PipelineState, &s))); if (!s) return;
        static const float at[6] = { 9, 9, -1, 1, 0, 0 }, cb[64] = { 0, 0, 0, 0, 1, 0, 0, 1, 0, 1, 1, 1 }; ID3D12Resource *a = upload(at, 24), *c = upload(cb, 256); D3D12_VERTEX_BUFFER_VIEW av = { a->GetGPUVirtualAddress(), 24, 8 }; clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r); list->SetPipelineState(s); list->SetGraphicsRootConstantBufferView(0, c->GetGPUVirtualAddress()); list->IASetVertexBuffers(1, 1, &av); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); list->DrawInstanced(4, 2, 0, 1); grab();
        color("instance 0, SV_InstanceID không kể StartInstance", px(10, 10), 0xff0000ff); color("instance 1", px(50, 50), 0xffffff00); color("chỗ không có hình", px(50, 10), 0xff000000);
    }
}
// ---- vòng bốn: phần mới ----
struct PipeLib : public ID3D12DeviceChild { // mingw chưa có ID3D12PipelineLibrary
    virtual HRESULT STDMETHODCALLTYPE StorePipeline(LPCWSTR, ID3D12PipelineState *) = 0; virtual HRESULT STDMETHODCALLTYPE LoadGraphicsPipeline(LPCWSTR, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *, REFIID, void **) = 0;
    virtual HRESULT STDMETHODCALLTYPE LoadComputePipeline(LPCWSTR, const D3D12_COMPUTE_PIPELINE_STATE_DESC *, REFIID, void **) = 0; virtual SIZE_T STDMETHODCALLTYPE GetSerializedSize(void) = 0; virtual HRESULT STDMETHODCALLTYPE Serialize(void *, SIZE_T) = 0; };
static const GUID IID_lib = { 0xc64226a8, 0x9201, 0x46af, { 0xb4, 0xcc, 0x53, 0xfb, 0x9f, 0xf7, 0x41, 0x4f } };
static bool reach(UINT64 v) { if (fence->GetCompletedValue() < v) wait(v); return true; }
static ID3D12Resource *defbuf(UINT64 n, D3D12_RESOURCE_STATES st = D3D12_RESOURCE_STATE_COMMON) { return make(bufdesc(n, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, st); }
static void t_near(void) { // ngăn descriptor và buffer bỏ đi rồi tạo lại, thường trúng đúng địa chỉ cũ: chỗ nhớ kết quả tra (gpu.nho) không được trả lời theo bản đã bỏ
    printf("Tạo lại ngăn và buffer cùng chỗ\n"); D3D12_DESCRIPTOR_RANGE cr = { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 2, 0, 0 }; D3D12_ROOT_PARAMETER p[3] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 4), par(D3D12_ROOT_PARAMETER_TYPE_CBV, 1), table(&cr) }; ID3D12RootSignature *r = root_make(3, p); ID3D12PipelineState *s = pso_make(r, ps_cb());
    int bad = 0, again = 0; SIZE_T was = 0; UINT64 va = 0; for (int i = 0; i < 12; i++) {
        const float g = (float)(i * 20) / 255, b = (float)(250 - i * 20) / 255; float m[128] = {}, k[4] = { 0, 0, 0, 1 }; m[5] = g; m[64 + 2] = b; ID3D12Resource *cb = upload(m, sizeof m); ID3D12DescriptorHeap *h = heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, i & 1 ? 8 : 4, true); if (!cb || !h) { bad++; break; }
        const SIZE_T at = h->GetCPUDescriptorHandleForHeapStart().ptr; const UINT64 v = cb->GetGPUVirtualAddress(); again += at == was || v == va; was = at; va = v;
        D3D12_CONSTANT_BUFFER_VIEW_DESC cd = { v + 256, 256 }; if (i & 2) dev->CreateConstantBufferView(&cd, { at }); else { dev->CreateConstantBufferView(&cd, cc); dev->CopyDescriptorsSimple(1, { at }, cc, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); }
        clear(0, 0, 0, 0); target(); list->SetGraphicsRootSignature(r); list->SetDescriptorHeaps(1, &h); list->SetPipelineState(s); list->SetGraphicsRoot32BitConstants(0, 4, k, 0); list->SetGraphicsRootConstantBufferView(1, v); list->SetGraphicsRootDescriptorTable(2, h->GetGPUDescriptorHandleForHeapStart()); list->DrawInstanced(3, 1, 0, 0);
        grab(); bad += !near8(px(5, 5), 0xff000000u | (UINT)(250 - i * 20) << 16 | (UINT)(i * 20) << 8); h->Release(); cb->Release(); }
    check(!bad, "tạo lại 12 lần: %d lần vẽ sai (%d lần trúng địa chỉ cũ)", bad, again); }
static std::vector<BYTE> cs_add(void) { // u0[id] += b0.x + id (byte address). Cộng nguyên tử: các Dispatch của một ExecuteIndirect chạy chồng lên nhau
    Code c; op(c, 89, { cbuf(0, 1, ALL) }); op(c, 157, { uav(0) }); cs_head(c, 16); op(c, ISHL, { dst(TEMP, 0, X), tid(0), immu(2, 2, 2, 2) }); 
    op(c, 30, { dst(TEMP, 0, Y), cbuf(0, 0, 0), tid(0) }); op(c, 173 /* ATOMIC_IADD */, { uav(0), srcr(TEMP, 0, 0), srcr(TEMP, 0, swz(1, 1, 1, 1)) }); op(c, RET, {}); return cs_make(c, 16); }
static void t_new(void) {
    printf("Phần mới\n"); HRESULT hr;
    { // root signature dài 60 DWORD hằng số: driver có thể chỉ có 128 byte push constant
        D3D12_ROOT_PARAMETER p[3] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 7, 40), par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 20), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *r = root_make(3, p); ID3D12PipelineState *s = cs_pso(r, cs_add()); ID3D12Resource *u = defbuf(256, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), *rb = readback(256); UINT k[20] = { 7 }, pad[40] = {};
        const UINT z4[4] = {}; (void)z4; list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRoot32BitConstants(0, 40, pad, 0); list->SetComputeRoot32BitConstants(1, 20, k, 0); list->SetComputeRootUnorderedAccessView(2, u->GetGPUVirtualAddress()); list->Dispatch(1, 1, 1); D3D12_RESOURCE_BARRIER ub = {}; ub.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; ub.UAV.pResource = u; list->ResourceBarrier(1, &ub); list->SetComputeRoot32BitConstant(1, 100, 0); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(rb, u); run();
        int w = 0; for (UINT i = 0; i < 16; i++) w += word(rb, i) != 107 + 2 * i; check(!w, "root signature 62 DWORD, đổi hằng giữa hai Dispatch: %d ô sai", w);
        // Dispatch gián tiếp có bộ đếm: 3 lệnh, bộ đếm cho 2; và lệnh đổi hằng root
        static const UINT args[12] = { 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0 }, cnt[1] = { 2 }; ID3D12Resource *ab = upload(args, 48), *cb = upload(cnt, 4); D3D12_INDIRECT_ARGUMENT_DESC ia = {}; ia.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH; D3D12_COMMAND_SIGNATURE_DESC cd = { 16, 1, &ia, 0 }; ID3D12CommandSignature *cs = NULL; OK(dev->CreateCommandSignature(&cd, NULL, ID(ID3D12CommandSignature, &cs)));
        ID3D12Resource *u2 = defbuf(256, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRoot32BitConstant(1, 1, 0); list->SetComputeRootUnorderedAccessView(2, u2->GetGPUVirtualAddress()); list->ExecuteIndirect(cs, 3, ab, 0, cb, 0); barrier(u2, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(rb, u2); run(); check(word(rb, 0) == 2, "Dispatch gián tiếp có bộ đếm chạy đúng 2 trên 3: %u", word(rb, 0));
        ID3D12RootSignature *r2 = root_make(3, p); static const UINT mix[12] = { 10, 1, 1, 1, 200, 1, 1, 1, 3000, 1, 1, 1 }; D3D12_INDIRECT_ARGUMENT_DESC i2[2] = {}; i2[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT; i2[0].Constant = { 1, 0, 1 }; i2[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH; D3D12_COMMAND_SIGNATURE_DESC c2 = { 16, 2, i2, 0 }; ID3D12CommandSignature *s2 = NULL; hr = dev->CreateCommandSignature(&c2, r2, ID(ID3D12CommandSignature, &s2)); check(SUCCEEDED(hr), "command signature đổi hằng root: %08lx", hr);
        if (s2) { ID3D12PipelineState *q = cs_pso(r2, cs_add()); ID3D12Resource *mb = upload(mix, 48), *u3 = defbuf(256, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); list->SetComputeRootSignature(r2); list->SetPipelineState(q); list->SetComputeRoot32BitConstants(1, 20, k, 0); list->SetComputeRootUnorderedAccessView(2, u3->GetGPUVirtualAddress()); list->ExecuteIndirect(s2, 3, mb, 0, NULL, 0); barrier(u3, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(rb, u3); run(); check(word(rb, 0) == 3210 && word(rb, 1) == 3213, "ba lệnh, mỗi lệnh một hằng: %u cần 3210", word(rb, 0)); }
    }
    { // vị ngữ ở nửa cao của số 64 bit
        D3D12_ROOT_PARAMETER none[1]; ID3D12RootSignature *r0 = root_make(0, none); ID3D12PipelineState *tri = pso_make(r0, ps_color()); UINT64 pv[1] = { 1ull << 40 }; ID3D12Resource *pb = upload(pv, 8); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->SetPredication(pb, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); list->DrawInstanced(3, 1, 0, 0); list->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO); grab(); color("vị ngữ 64 bit chỉ có bit cao", px(5, 5), 0xff00ff00);
        // chép chiều sâu sang ảnh màu rồi ngược lại
        D3D12_CLEAR_VALUE cv = {}; cv.Format = DXGI_FORMAT_D32_FLOAT; ID3D12Resource *z = make(texdesc(W_, W_, DXGI_FORMAT_R32_TYPELESS, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_DEPTH_WRITE, NULL), *c = make(texdesc(W_, W_, DXGI_FORMAT_R32_FLOAT), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *rb = readback(PITCH * W_); D3D12_DEPTH_STENCIL_VIEW_DESC dd = {}; dd.Format = DXGI_FORMAT_D32_FLOAT; dd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D; dev->CreateDepthStencilView(z, &dd, dc);
        list->ClearDepthStencilView(dc, D3D12_CLEAR_FLAG_DEPTH, 0.375f, 0, 0, NULL); barrier(z, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(c, z); barrier(c, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); tex_out(c, 0, rb, 0, W_, W_, PITCH, DXGI_FORMAT_R32_FLOAT); run(); float f; UINT u = word(rb, 100); memcpy(&f, &u, 4); check(f == 0.375f, "chép chiều sâu sang ảnh màu: %g", f);
    }
    { // ảnh trong heap CPU thấy được: WriteToSubresource rồi ReadFromSubresource
        D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_CUSTOM; hp.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_WRITE_BACK; hp.MemoryPoolPreference = D3D12_MEMORY_POOL_L0; D3D12_RESOURCE_DESC d = texdesc(16, 8, DXGI_FORMAT_R8G8B8A8_UNORM); ID3D12Resource *t = NULL; hr = dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, NULL, ID(ID3D12Resource, &t)); check(SUCCEEDED(hr) && t, "ảnh trong heap tự chọn");
        if (t) { UINT in[128], out[128] = {}; for (int i = 0; i < 128; i++) in[i] = i * 0x01010101u; D3D12_BOX b = { 4, 2, 0, 8, 4, 1 }; UINT part[8]; check(SUCCEEDED(t->Map(0, NULL, NULL)) && SUCCEEDED(t->WriteToSubresource(0, NULL, in, 64, 512)) && SUCCEEDED(t->ReadFromSubresource(out, 64, 512, 0, NULL)) && !memcmp(in, out, 512), "WriteToSubresource, ReadFromSubresource cả ảnh"); t->ReadFromSubresource(part, 16, 32, 0, &b); check(part[0] == in[2 * 16 + 4] && part[7] == in[3 * 16 + 7], "đọc một góc"); }
    }
    { // hai hàng đợi phụ thuộc chéo, nhiều vòng: compute cộng, direct chép
        D3D12_ROOT_PARAMETER p[2] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 4), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *r = root_make(2, p); ID3D12PipelineState *s = cs_pso(r, cs_add()); ID3D12Resource *u = defbuf(64), *rb = readback(64 * 20); ID3D12Fence *a = NULL, *b = NULL; dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &a)); dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &b)); int w = 0;
        ID3D12CommandAllocator *ca[20], *da[20]; ID3D12GraphicsCommandList *cl[20], *dl[20];
        for (int i = 0; i < 20; i++) { dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, ID(ID3D12CommandAllocator, &ca[i])); dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, ca[i], s, ID(ID3D12GraphicsCommandList, &cl[i])); dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &da[i])); dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, da[i], NULL, ID(ID3D12GraphicsCommandList, &dl[i]));
            cl[i]->SetComputeRootSignature(r); cl[i]->SetComputeRoot32BitConstant(0, 1, 0); cl[i]->SetComputeRootUnorderedAccessView(1, u->GetGPUVirtualAddress()); D3D12_RESOURCE_BARRIER ub = {}; ub.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; ub.UAV.pResource = u; for (int k = 0; k < 10; k++) { cl[i]->Dispatch(1, 1, 1); cl[i]->ResourceBarrier(1, &ub); } cl[i]->Close(); dl[i]->CopyBufferRegion(rb, 64 * i, u, 0, 64); dl[i]->Close(); }
        for (int i = 0; i < 20; i++) { ID3D12CommandList *x = cl[i], *y = dl[i]; if (i) queue2->Wait(b, i); queue2->ExecuteCommandLists(1, &x); queue2->Signal(a, i + 1); queue->Wait(a, i + 1); queue->ExecuteCommandLists(1, &y); queue->Signal(b, i + 1); } queue->Signal(fence, ++mark); reach(mark);
        for (int i = 0; i < 20; i++) w += word(rb, 16 * i) != (UINT)(10 * (i + 1)); check(!w, "20 vòng compute rồi chép, hai hàng đợi chờ nhau: %d vòng sai", w); for (int i = 0; i < 20; i++) { cl[i]->Release(); ca[i]->Release(); dl[i]->Release(); da[i]->Release(); }
    }
    { // tài nguyên dành chỗ
        D3D12_FEATURE_DATA_D3D12_OPTIONS o = {}; dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o)); D3D12_RESOURCE_DESC d = bufdesc(4 * 65536, D3D12_RESOURCE_FLAG_NONE); ID3D12Resource *t = NULL; hr = dev->CreateReservedResource(&d, D3D12_RESOURCE_STATE_COPY_DEST, NULL, ID(ID3D12Resource, &t)); printf("  tầng tiled resource: %d\n", o.TiledResourcesTier); check(SUCCEEDED(hr) == (o.TiledResourcesTier > 0), "CreateReservedResource khớp với tầng đã khai: %08lx", hr);
        if (t) {
            UINT n = 0, ns = 1; D3D12_PACKED_MIP_INFO pk; D3D12_TILE_SHAPE sh; D3D12_SUBRESOURCE_TILING st; dev->GetResourceTiling(t, &n, &pk, &sh, &ns, 0, &st); check(n == 4 && sh.WidthInTexels == 65536 && st.WidthInTiles == 4, "buffer 256 KB có 4 ô"); D3D12_HEAP_DESC hd = {}; hd.SizeInBytes = 8 * 65536; hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT; hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS; ID3D12Heap *h = NULL; OK(dev->CreateHeap(&hd, ID(ID3D12Heap, &h)));
            // ô 0 và ô 2 cùng trỏ vào ô nhớ 5, ô 1 trỏ vào 6, ô 3 để trống
            D3D12_TILED_RESOURCE_COORDINATE at[1] = {}; D3D12_TILE_REGION_SIZE rs[1] = {}; rs[0].NumTiles = 4; D3D12_TILE_RANGE_FLAGS fl[4] = { D3D12_TILE_RANGE_FLAG_NONE, D3D12_TILE_RANGE_FLAG_NONE, D3D12_TILE_RANGE_FLAG_NONE, D3D12_TILE_RANGE_FLAG_NULL }; UINT off[4] = { 5, 6, 5, 0 }, cnt[4] = { 1, 1, 1, 1 }; queue->UpdateTileMappings(t, 1, at, rs, h, 4, fl, off, cnt, D3D12_TILE_MAPPING_FLAG_NONE);
            UINT v[4] = { 0x11111111, 0x22222222, 0x33333333, 0x44444444 }; ID3D12Resource *up = upload(v, 16), *rb = readback(64); for (int i = 0; i < 2; i++) list->CopyBufferRegion(t, i * 65536 + 128, up, i * 4, 4); barrier(t, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); for (int i = 0; i < 4; i++) list->CopyBufferRegion(rb, i * 4, t, i * 65536 + 128, 4); run(); check(word(rb, 0) == v[0] && word(rb, 1) == v[1] && word(rb, 2) == v[0], "hai ô chung một chỗ nhớ: %08x %08x %08x", word(rb, 0), word(rb, 1), word(rb, 2)); check(word(rb, 3) == 0 || o.TiledResourcesTier < 2, "ô trống đọc ra 0: %08x", word(rb, 3));
            D3D12_RESOURCE_DESC id = texdesc(512, 512, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_NONE, 1, 10); id.Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE; ID3D12Resource *g = NULL; hr = dev->CreateReservedResource(&id, D3D12_RESOURCE_STATE_COPY_DEST, NULL, ID(ID3D12Resource, &g)); check(SUCCEEDED(hr), "ảnh dành chỗ 512 x 512: %08lx", hr);
            if (g) { D3D12_SUBRESOURCE_TILING sb[10]; ns = 10; dev->GetResourceTiling(g, &n, &pk, &sh, &ns, 0, sb); check(sh.WidthInTexels == 128 && sh.HeightInTexels == 128 && sb[0].WidthInTiles == 4 && sb[1].StartTileIndexInOverallResource == 16 && pk.NumStandardMips >= 2 && pk.NumStandardMips + pk.NumPackedMips == 10, "ô ảnh %u x %u, %u mip riêng, %u mip gộp trong %u ô, tổng %u", sh.WidthInTexels, sh.HeightInTexels, pk.NumStandardMips, pk.NumPackedMips, pk.NumTilesForPackedMips, n);
                hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES; hd.SizeInBytes = 32 * 65536; ID3D12Heap *h2 = NULL; OK(dev->CreateHeap(&hd, ID(ID3D12Heap, &h2))); D3D12_TILED_RESOURCE_COORDINATE c[1] = {}; c[0].X = 1; c[0].Y = 2; D3D12_TILE_REGION_SIZE z[1] = {}; z[0].NumTiles = 4; z[0].UseBox = TRUE; z[0].Width = 2; z[0].Height = 2; z[0].Depth = 1; UINT o1 = 3, k1 = 4; queue->UpdateTileMappings(g, 1, c, z, h2, 1, NULL, &o1, &k1, D3D12_TILE_MAPPING_FLAG_NONE);
                std::vector<UINT> px4(65536); for (int i = 0; i < 65536; i++) px4[i] = 0xff000000u | i; ID3D12Resource *u4 = upload(px4.data(), 4 * 65536), *r4 = readback(4 * 65536); ID3D12GraphicsCommandList *l = list; l->CopyTiles(g, c, z, u4, 0, D3D12_TILE_COPY_FLAG_LINEAR_BUFFER_TO_SWIZZLED_TILED_RESOURCE); barrier(g, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); l->CopyTiles(g, c, z, r4, 0, D3D12_TILE_COPY_FLAG_SWIZZLED_TILED_RESOURCE_TO_LINEAR_BUFFER); run(); int w = 0; for (UINT i = 0; i < 65536; i += 97) w += word(r4, i) != px4[i]; check(!w, "CopyTiles đi rồi về 4 ô: %d điểm sai", w); }
        }
    }
    { // thư viện pipeline: cất, ghi ra, đọc lại, nạp theo tên
        ID3D12Device1 *d1 = NULL; dev->QueryInterface(ID(ID3D12Device1, &d1)); PipeLib *a = NULL, *b = NULL; D3D12_ROOT_PARAMETER none[1]; ID3D12RootSignature *r0 = root_make(0, none); ID3D12PipelineState *t = pso_make(r0, ps_color()), *q = NULL; OK(d1->CreatePipelineLibrary(NULL, 0, IID_lib, (void **)&a)); check(SUCCEEDED(a->StorePipeline(L"tam giác", t)) && FAILED(a->StorePipeline(L"tam giác", t)), "cất một lần thì được, trùng tên thì lỗi"); SIZE_T n = a->GetSerializedSize(); std::vector<BYTE> blob(n); check(n > 64 && SUCCEEDED(a->Serialize(blob.data(), n)), "ghi ra %u byte", (UINT)n); hr = d1->CreatePipelineLibrary(blob.data(), n, IID_lib, (void **)&b); check(SUCCEEDED(hr), "đọc lại: %08lx", hr);
        static std::vector<BYTE> vs = vs_pass(), ps = ps_color(); D3D12_COMPUTE_PIPELINE_STATE_DESC cd = {}; std::vector<BYTE> cs = cs_add(); D3D12_ROOT_PARAMETER p[2] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 4), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *r = root_make(2, p); cd.pRootSignature = r; cd.CS = { cs.data(), cs.size() }; check(b && FAILED(b->LoadComputePipeline(L"không có", &cd, ID(ID3D12PipelineState, &q))) && !q, "tên lạ thì lỗi"); ID3D12PipelineState *c1 = cs_pso(r, cs); a->StorePipeline(L"cộng", c1); check(SUCCEEDED(a->LoadComputePipeline(L"cộng", &cd, ID(ID3D12PipelineState, &q))) && q, "nạp pipeline compute theo tên"); q = NULL; cd.pRootSignature = r0; check(FAILED(a->LoadComputePipeline(L"cộng", &cd, ID(ID3D12PipelineState, &q))), "tên đúng mà mô tả khác thì lỗi"); if (b) { blob[n - 1] ^= 1; PipeLib *e = NULL; check(FAILED(d1->CreatePipelineLibrary(blob.data(), n, IID_lib, (void **)&e)), "tệp hỏng thì lỗi"); }
        HANDLE sh = NULL; ID3D12Fence *f = NULL, *g = NULL; dev->CreateFence(4, D3D12_FENCE_FLAG_SHARED, ID(ID3D12Fence, &f)); check(SUCCEEDED(dev->CreateSharedHandle(f, NULL, GENERIC_ALL, NULL, &sh)) && SUCCEEDED(dev->OpenSharedHandle(sh, ID(ID3D12Fence, &g))) && g && g->GetCompletedValue() == 4 && CloseHandle(sh), "fence chung qua handle"); check(FAILED(dev->CreateSharedHandle(fence, NULL, GENERIC_ALL, NULL, &sh)), "fence không có cờ SHARED thì lỗi");
    }
    { // render pass: mở bằng CLEAR và DISCARD
        struct RP { D3D12_CPU_DESCRIPTOR_HANDLE h; UINT begin, fmt; float c[4]; UINT end, pad; UINT64 res[6]; }; static_assert(sizeof(RP) == 88, "D3D12_RENDER_PASS_RENDER_TARGET_DESC"); // mingw chưa có ID3D12GraphicsCommandList4: gọi thẳng theo số thứ tự trong bảng hàm
        typedef void (STDMETHODCALLTYPE *BeginFn)(void *, UINT, const RP *, const void *, UINT); typedef void (STDMETHODCALLTYPE *EndFn)(void *); void **vt = *(void ***)list; BeginFn begin = (BeginFn)vt[68]; EndFn end = (EndFn)vt[69]; D3D12_ROOT_PARAMETER none[1]; ID3D12RootSignature *r0 = root_make(0, none); ID3D12PipelineState *tri = pso_make(r0, ps_color()); RP rd = { rat(0), 2, DXGI_FORMAT_R8G8B8A8_UNORM, { 0, 0, 1, 1 }, 1, 0, {} };
        target(); begin(list, 1, &rd, NULL, 0); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(3, 1, 0, 0); end(list); grab(); color("render pass: chỗ vẽ", px(5, 5), 0xff00ff00); color("render pass: chỗ xóa", px(60, 60), 0xffff0000);
        rd.begin = 0; target(); begin(list, 1, &rd, NULL, 0); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(6, 1, 0, 0); end(list); grab(); color("render pass bỏ nội dung cũ, vẽ kín", px(5, 5), 0xff00ff00);
        // rào cho tài nguyên khác giữa hai lệnh vẽ không được làm mất hình
        ID3D12Resource *bf = make(bufdesc(256), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *up = upload(NULL, 256); clear(0, 0, 0, 1); list->CopyBufferRegion(bf, 0, vb, 0, 96); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->DrawInstanced(3, 1, 3, 0); barrier(bf, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER); D3D12_VERTEX_BUFFER_VIEW bv = { bf->GetGPUVirtualAddress(), 96, 32 }; list->IASetVertexBuffers(0, 1, &bv); list->DrawInstanced(3, 1, 0, 0); grab(); (void)up; color("vertex buffer vừa chép, rào giữa pass", px(5, 5), 0xff00ff00); color("lệnh vẽ trước rào còn nguyên", px(60, 40), 0xff000033);
    }
}

// ---- shader nhiều tầng: viết bằng HLSL, và một shader DXIL dựng sẵn ----
static const BYTE dxil_cs[] = { // tests/dxil_ghep.py: SM 6.0, u0[id] = id * 3 + 7 (byte address)
    68,88,66,67,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,16,4,0,0,1,0,0,0,36,0,0,0,68,88,73,76,228,3,0,0,96,0,5,0,249,0,0,0,68,88,73,76,0,1,0,0,16,0,0,0,204,3,0,0,66,67,192,222,33,12,0,0,240,0,0,0,11,130,32,0,2,0,0,0,14,0,0,0,7,193,162,
    24,32,69,145,128,144,161,192,65,192,88,82,144,161,66,68,130,164,0,25,50,66,44,5,200,144,17,34,71,114,128,140,20,33,134,10,134,15,7,129,35,25,64,200,80,50,128,144,9,2,0,0,0,137,32,0,0,80,0,0,0,50,34,72,9,32,100,133,4,147,34,227,132,
    161,140,11,132,164,76,16,120,35,0,115,4,96,48,16,48,71,128,208,176,103,184,252,9,123,8,201,15,129,102,88,136,161,4,128,48,104,184,252,9,123,8,201,95,9,105,67,154,97,168,2,8,130,96,176,109,184,252,9,123,8,201,95,9,201,161,34,129,72,
    35,231,33,162,9,33,164,161,6,32,8,102,0,140,26,46,127,194,30,66,242,185,141,42,86,98,242,139,219,30,170,0,16,4,65,140,26,46,127,194,30,66,242,185,141,42,86,98,242,145,219,30,170,0,130,32,8,108,26,46,127,194,30,66,242,87,66,90,137,201,
    47,110,123,40,3,64,16,4,9,108,26,46,127,194,30,66,242,87,66,90,137,201,71,110,123,40,3,8,130,32,8,108,26,46,127,194,30,66,242,59,132,33,26,9,113,26,105,168,2,8,130,32,176,103,184,252,9,123,8,201,159,44,7,185,237,161,6,32,8,230,8,2,
    107,134,203,159,176,135,144,124,228,182,133,161,6,32,120,140,26,46,127,194,30,66,242,165,103,65,166,193,161,130,133,24,106,0,130,192,160,225,242,39,236,33,36,191,112,168,8,185,237,161,10,32,8,130,192,20,105,138,40,97,242,129,6,27,74,
    0,130,18,0,162,101,8,33,144,45,70,9,35,132,71,184,40,32,148,16,66,8,97,144,166,57,71,0,10,0,0,0,19,20,114,192,135,116,96,135,54,104,135,121,104,3,114,192,135,13,175,80,14,109,208,14,122,80,14,109,0,15,122,48,7,114,160,7,115,32,7,109,
    144,14,113,160,7,115,32,7,109,144,14,120,160,7,115,32,7,109,144,14,113,96,7,122,48,7,114,208,6,233,48,7,114,160,7,115,32,7,109,144,14,118,64,7,122,96,7,116,208,6,230,16,7,118,160,7,115,32,7,109,96,14,115,32,7,122,48,7,114,208,6,230,
    96,7,116,160,7,118,64,7,109,224,14,120,160,7,113,96,7,122,48,7,114,160,7,118,64,7,67,28,10,0,0,0,0,0,0,0,0,0,24,226,88,64,0,0,0,0,0,0,0,0,192,16,7,3,2,0,0,0,0,0,0,0,0,134,56,26,16,0,0,0,0,0,0,0,0,144,5,2,0,0,4,0,0,0,20,172,4,202,162,
    64,10,161,24,232,25,241,25,0,234,6,121,24,0,0,47,0,0,0,19,132,128,152,32,112,203,2,65,30,224,96,130,16,20,19,132,192,152,32,60,202,4,33,56,38,8,29,51,65,8,144,5,194,56,204,195,4,33,72,38,8,21,176,128,104,135,112,72,7,119,216,176,4,
    194,16,4,68,97,24,6,176,33,112,54,16,192,3,0,27,134,131,32,54,16,1,146,68,27,4,34,216,48,40,75,176,161,96,26,0,146,70,40,228,128,15,110,96,15,229,32,15,243,144,14,239,224,14,83,2,105,132,67,14,248,224,6,243,128,14,225,64,14,229,32,
    15,173,240,14,228,80,14,236,48,37,152,70,56,228,128,15,110,80,14,238,64,15,242,144,15,176,240,14,233,224,14,244,48,15,83,2,106,4,67,14,248,224,6,242,80,14,243,240,14,245,32,15,227,80,14,243,48,37,120,0,0,0,0,113,32,0,0,14,0,0,0,4,64,
    48,0,210,80,128,52,92,190,243,248,211,17,17,192,32,14,62,114,219,36,32,13,151,239,60,190,16,17,192,68,132,64,51,44,4,13,84,195,229,59,143,31,80,69,65,68,236,228,68,132,143,220,54,0,97,32,0,0,20,0,0,0,19,4,65,44,16,0,0,0,5,0,0,0,20,
    74,55,160,228,202,160,28,138,160,20,3,102,0,104,148,0,0,0,0,35,6,6,0,130,96,96,81,72,52,98,144,0,32,8,6,24,133,8,146,196,148,128,72,5,8,20,129,220,136,65,3,128,32,24,104,23,66,4,135,112,28,135,129,0,0,0,0,0,0,0,0,};

static void vtex(void) { D3D12_VERTEX_BUFFER_VIEW v = vbv; list->IASetVertexBuffers(0, 1, &v); }
static ID3D12PipelineState *stage_pso(ID3D12RootSignature *r, const std::vector<BYTE> &vs, const std::vector<BYTE> &hs, const std::vector<BYTE> &ds, const std::vector<BYTE> &gs, const std::vector<BYTE> &ps, D3D12_PRIMITIVE_TOPOLOGY_TYPE topo, const D3D12_STREAM_OUTPUT_DESC *so = NULL) {
    static const D3D12_INPUT_ELEMENT_DESC el[2] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 } };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = {}; d.pRootSignature = r; d.VS = { vs.data(), vs.size() }; if (hs.size()) d.HS = { hs.data(), hs.size() }; if (ds.size()) d.DS = { ds.data(), ds.size() }; if (gs.size()) d.GS = { gs.data(), gs.size() }; if (ps.size()) d.PS = { ps.data(), ps.size() }; d.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; d.SampleMask = ~0u; d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; d.RasterizerState.DepthClipEnable = TRUE;
    d.InputLayout = { el, 2 }; d.PrimitiveTopologyType = topo; d.NumRenderTargets = 1; d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; if (so) d.StreamOutput = *so; ID3D12PipelineState *p = NULL; OK(dev->CreateGraphicsPipelineState(&d, ID(ID3D12PipelineState, &p))); return p; }
static std::vector<BYTE> hlsl(const char *src, const char *target);
static void t_stage(void) {
    printf("Shader nhiều tầng, DXIL\n"); std::vector<BYTE> none; D3D12_ROOT_SIGNATURE_DESC rd = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT }; ID3DBlob *b = NULL; ID3D12RootSignature *r = NULL; OK(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &b, NULL)); OK(dev->CreateRootSignature(0, b->GetBufferPointer(), b->GetBufferSize(), ID(ID3D12RootSignature, &r)));
    { D3D12_ROOT_PARAMETER p[1] = { par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *rx = root_make(1, p); ID3D12PipelineState *s = cs_pso(rx, std::vector<BYTE>(dxil_cs, dxil_cs + sizeof(dxil_cs))); if (s) { ID3D12Resource *u = defbuf(64, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), *rb = readback(64); list->SetComputeRootSignature(rx); list->SetPipelineState(s); list->SetComputeRootUnorderedAccessView(0, u->GetGPUVirtualAddress()); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(rb, u); run(); int w = 0; for (UINT i = 0; i < 16; i++) w += word(rb, i) != i * 3 + 7; check(!w, "shader DXIL (SM 6.0) qua root UAV: %d ô sai", w); } }
    const char *io = "struct V { float4 p : SV_Position; float4 c : COLOR; };\n"; std::string h = io; std::vector<BYTE> vs = hlsl((h + "V main(float4 p : POSITION, float4 c : COLOR) { V o; o.p = p; o.c = c; return o; }").c_str(), "vs_5_0"), ps = hlsl((h + "float4 main(V i) : SV_Target { return i.c; }").c_str(), "ps_5_0");
    if (vs.empty() || ps.empty()) return;
    { std::vector<BYTE> gs = hlsl((h + "[maxvertexcount(4)] void main(point V i[1], inout TriangleStream<V> s) { V o; o.c = i[0].c; float2 k[4] = { float2(-1, 1), float2(0, 1), float2(-1, 0), float2(0, 0) }; for (int j = 0; j < 4; j++) { o.p = float4(k[j], 0.5, 1); s.Append(o); } }").c_str(), "gs_5_0");
      if (!gs.empty()) { ID3D12PipelineState *s = stage_pso(r, vs, none, none, gs, ps, D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r); list->SetPipelineState(s); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST); vtex(); list->DrawInstanced(1, 1, 0, 0); grab(); color("geometry shader: một điểm thành ô vuông", px(10, 10), 0xff00ff00); color("geometry shader: ngoài ô vuông", px(50, 50), 0xff000000); } else printf("  bỏ qua geometry shader: trình dịch HLSL chưa nhận\n"); }
    { std::vector<BYTE> hs = hlsl((h + "struct T { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; };\nT pc(InputPatch<V, 3> p) { T t; t.e[0] = t.e[1] = t.e[2] = 4; t.i = 4; return t; }\n[domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"pc\")] V main(InputPatch<V, 3> p, uint i : SV_OutputControlPointID) { return p[i]; }").c_str(), "hs_5_0"),
        ds = hlsl((h + "struct T { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; };\n[domain(\"tri\")] V main(T t, float3 w : SV_DomainLocation, const OutputPatch<V, 3> p) { V o; o.p = p[0].p * w.x + p[1].p * w.y + p[2].p * w.z; o.c = float4(0, 1, 1, 1); return o; }").c_str(), "ds_5_0");
      if (!hs.empty() && !ds.empty()) { ID3D12PipelineState *s = stage_pso(r, vs, hs, ds, none, ps, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH); clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r); list->SetPipelineState(s); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST); vtex(); list->DrawInstanced(3, 1, 0, 0); grab(); color("tessellation: trong mảnh", px(5, 5), 0xffffff00); color("tessellation: ngoài mảnh", px(60, 60), 0xff000000); } else printf("  bỏ qua tessellation: trình dịch HLSL chưa nhận\n"); }
    { static const D3D12_SO_DECLARATION_ENTRY de[2] = { { 0, "SV_Position", 0, 0, 4, 0 }, { 0, "COLOR", 0, 0, 2, 0 } }; UINT st = 24; D3D12_STREAM_OUTPUT_DESC so = { de, 2, &st, 1, 0 }; ID3D12PipelineState *s = stage_pso(r, vs, none, none, none, none, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, &so);
      if (s) { ID3D12Resource *o = make(bufdesc(1024), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *rb = readback(1024); D3D12_STREAM_OUTPUT_BUFFER_VIEW sv = { o->GetGPUVirtualAddress(), 512, o->GetGPUVirtualAddress() + 768 }; static const UINT zero[4] = {}; ID3D12Resource *z = upload(zero, 16); list->CopyBufferRegion(o, 768, z, 0, 16); barrier(o, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT); target(); list->SetGraphicsRootSignature(r); list->SetPipelineState(s); vtex(); list->SOSetTargets(0, 1, &sv); list->DrawInstanced(3, 1, 0, 0); list->DrawInstanced(3, 1, 3, 0); list->SOSetTargets(0, 1, NULL); barrier(o, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyResource(rb, o); run();
        float f[12]; for (int i = 0; i < 12; i++) { UINT u = word(rb, i); memcpy(&f[i], &u, 4); } check(f[0] == -1 && f[1] == 1 && f[5] == 1 && f[6] == 1, "stream output: đỉnh đầu (%g %g), màu %g", f[0], f[1], f[5]); check(word(rb, 192) == 144, "stream output ghi nối %u byte, cần 144", word(rb, 192)); } }
    { // PSO dạng dòng (CreatePipelineState), gọi theo số thứ tự trong bảng hàm
        struct { alignas(void *) UINT t0; ID3D12RootSignature *r; alignas(void *) UINT t1; D3D12_SHADER_BYTECODE cs; } sd = { 0, r, 6, { NULL, 0 } }; D3D12_ROOT_PARAMETER p[2] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 4), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; std::vector<BYTE> cs = cs_add(); sd.r = root_make(2, p); sd.cs = { cs.data(), cs.size() }; struct { SIZE_T n; void *p; } desc = { sizeof(sd), &sd }; ID3D12PipelineState *s = NULL; typedef HRESULT (STDMETHODCALLTYPE *Fn)(void *, const void *, REFIID, void **); HRESULT hr = ((Fn)(*(void ***)dev)[47])(dev, &desc, ID(ID3D12PipelineState, &s)); check(SUCCEEDED(hr) && s, "CreatePipelineState dạng dòng: %08lx", hr); }
}

// ---- đo: d12.exe do ----
static double ms_now(void) { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return a.QuadPart * 1000.0 / f.QuadPart; }
static std::vector<BYTE> ps_const(float r, float g, float b) { UINT v[4]; float f[4] = { r, g, b, 1 }; memcpy(v, f, 16); Code c; ps_io(c); op(c, MOV, { dst(OUTPUT, 0, XYZW), immu(v[0], v[1], v[2], v[3]) }); op(c, RET, {}); return ps_make(c); }
// ---- vòng năm: buffer bắt đầu ở chỗ lẻ, đổi buffer trong lệnh gián tiếp, ba hàng đợi, heap ----
static D3D12_SHADER_RESOURCE_VIEW_DESC srv_of(UINT64 first, UINT n, UINT stride) { D3D12_SHADER_RESOURCE_VIEW_DESC d = {}; d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER; d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; d.Buffer.FirstElement = first; d.Buffer.NumElements = n; d.Buffer.StructureByteStride = stride; return d; }
static D3D12_UNORDERED_ACCESS_VIEW_DESC uav_of(UINT64 first, UINT n, UINT stride) { D3D12_UNORDERED_ACCESS_VIEW_DESC d = {}; d.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; d.Buffer.FirstElement = first; d.Buffer.NumElements = n; d.Buffer.StructureByteStride = stride; return d; }
static ID3D12Resource *uavbuf(UINT64 n) { return make(bufdesc(n, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); }
static void t_lean(void) {
    printf("Buffer lệch lề, lệnh gián tiếp đổi buffer, hàng đợi song song, heap\n"); UINT in[1024]; for (UINT i = 0; i < 1024; i++) in[i] = i; ID3D12Resource *src = upload(in, 4096), *rb = readback(4096);
    { // mỗi view một chỗ bắt đầu lẻ
        D3D12_DESCRIPTOR_RANGE rg[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 2, 0, 0, 4 } }; D3D12_ROOT_PARAMETER p[1] = { table(rg, 2) }; ID3D12RootSignature *r = root_make(1, p);
        ID3D12PipelineState *s = cs_pso(r, hlsl("struct A { uint a, b, c; }; struct B { uint a, b, c, d, e; }; StructuredBuffer<A> one : register(t0); StructuredBuffer<B> m0 : register(t1); StructuredBuffer<B> m1 : register(t2); StructuredBuffer<B> m2 : register(t3); RWStructuredBuffer<A> o : register(u0); RWByteAddressBuffer q : register(u1);"
            " [numthreads(8, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { uint n, st, m; one.GetDimensions(n, st); o.GetDimensions(m, st); A x; x.a = one[id.x].b; x.b = id.x % 3 == 0 ? m0[id.x].e : id.x % 3 == 1 ? m1[id.x].e : m2[id.x].e; x.c = n * 1000 + m; o[id.x] = x; uint was; q.InterlockedAdd(4 * (id.x & 1), id.x + 1, was); q.Store(8 + 4 * id.x, one[id.x].c * 2); }", "cs_5_0")); if (!s) return;
        ID3D12Resource *u = uavbuf(4096); D3D12_SHADER_RESOURCE_VIEW_DESC d = srv_of(1, 9, 12); dev->CreateShaderResourceView(src, &d, vat(48)); static const UINT at[3] = { 3, 7, 12 }; for (UINT k = 0; k < 3; k++) { d = srv_of(at[k], 10 + k, 20); dev->CreateShaderResourceView(src, &d, vat(49 + k)); }
        D3D12_UNORDERED_ACCESS_VIEW_DESC e = uav_of(5, 11, 12); dev->CreateUnorderedAccessView(u, NULL, &e, vat(52)); e = {}; e.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; e.Format = DXGI_FORMAT_R32_TYPELESS; e.Buffer.FirstElement = 260; e.Buffer.NumElements = 64; e.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW; dev->CreateUnorderedAccessView(u, NULL, &e, vat(53));
        list->SetDescriptorHeaps(1, &views); list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRootDescriptorTable(0, gat(48)); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 4096); run();
        UINT a = 0, b = 0, c = 0, q = 0, out = 0; for (UINT i = 0; i < 8; i++) { a += word(rb, 15 + 3 * i) != 3 * (1 + i) + 1; b += word(rb, 16 + 3 * i) != 5 * (at[i % 3] + i) + 4; c += word(rb, 17 + 3 * i) != 9011; q += word(rb, 262 + i) != 2 * (3 * (1 + i) + 2); } for (UINT i = 0; i < 15; i++) out += word(rb, i) != 0; for (UINT i = 39; i < 260; i++) out += word(rb, i) != 0;
        check(!a, "structured buffer bắt đầu ở phần tử 1, bước 12: %u sai", a); check(!b, "ba view bắt đầu ở phần tử 3, 7, 12, bước 20: %u sai", b); check(!c, "GetDimensions của view lệch lề: %u sai (%u)", c, word(rb, 17)); check(!out, "UAV bước 12 bắt đầu ở phần tử 5: %u ô ngoài view bị ghi", out); check(!q && word(rb, 260) == 16 && word(rb, 261) == 20, "UAV raw bắt đầu ở byte 1040, có atomic: %u sai, %u %u", q, word(rb, 260), word(rb, 261));
        d = srv_of(2, 8, 12); dev->CreateShaderResourceView(src, &d, cpu->GetCPUDescriptorHandleForHeapStart()); dev->CopyDescriptorsSimple(1, vat(48), cpu->GetCPUDescriptorHandleForHeapStart(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        barrier(u, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS); list->SetDescriptorHeaps(1, &views); list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRootDescriptorTable(0, gat(48)); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 4096); run(); check(word(rb, 15) == 7 && word(rb, 17) == 8011, "chép descriptor thì độ lệch đi theo: %u %u", word(rb, 15), word(rb, 17));
    }
    { // buffer có định dạng bắt đầu ở phần tử lẻ: 12, 28 byte và 12 byte một phần tử
        D3D12_DESCRIPTOR_RANGE g[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 3 } }; D3D12_ROOT_PARAMETER p[1] = { table(g, 2) }; ID3D12RootSignature *r = root_make(1, p); ID3D12PipelineState *s = cs_pso(r, hlsl("Buffer<uint> a : register(t0); Buffer<uint2> b : register(t1); Buffer<uint3> c : register(t2); RWBuffer<uint> o : register(u0); [numthreads(8, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { uint n, m; a.GetDimensions(n); o.GetDimensions(m); uint was; o[id.x] = a[id.x] * 1000 + b[id.x].y; o[8 + id.x] = c[id.x].x + c[id.x].z; InterlockedAdd(o[16], 1, was); if (id.x == 0) { o[17] = n * 100 + m; o[18] = a[60]; } }", "cs_5_0")); if (!s) return;
        ID3D12Resource *u = uavbuf(1024); D3D12_SHADER_RESOURCE_VIEW_DESC d = {}; d.ViewDimension = D3D12_SRV_DIMENSION_BUFFER; d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; d.Format = DXGI_FORMAT_R32_UINT; d.Buffer.FirstElement = 3; d.Buffer.NumElements = 40; dev->CreateShaderResourceView(src, &d, vat(48));
        d.Format = DXGI_FORMAT_R32G32_UINT; d.Buffer.FirstElement = 5; d.Buffer.NumElements = 20; dev->CreateShaderResourceView(src, &d, vat(49)); d.Format = DXGI_FORMAT_R32G32B32_UINT; d.Buffer.FirstElement = 7; dev->CreateShaderResourceView(src, &d, vat(50));
        D3D12_UNORDERED_ACCESS_VIEW_DESC e = {}; e.ViewDimension = D3D12_UAV_DIMENSION_BUFFER; e.Format = DXGI_FORMAT_R32_UINT; e.Buffer.FirstElement = 7; e.Buffer.NumElements = 50; dev->CreateUnorderedAccessView(u, NULL, &e, vat(51));
        list->SetDescriptorHeaps(1, &views); list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRootDescriptorTable(0, gat(48)); list->Dispatch(1, 1, 1); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 1024); list->CopyBufferRegion(rb, 1024, src, 0, 1024); run();
        UINT x = 0, y = 0; for (UINT i = 0; i < 8; i++) { x += word(rb, 7 + i) != word(rb, 256 + 3 + i) * 1000 + word(rb, 256 + 10 + 2 * i + 1); y += word(rb, 15 + i) != word(rb, 256 + 21 + 3 * i) + word(rb, 256 + 21 + 3 * i + 2); } check(!x && !y, "buffer có định dạng bắt đầu ở phần tử 3, 5, 7: %u, %u sai", x, y); check(word(rb, 23) == 8 && word(rb, 24) == 4050, "UAV có định dạng: atomic %u, GetDimensions %u", word(rb, 23), word(rb, 24)); check(word(rb, 0) == 0 && word(rb, 6) == 0, "không ghi trước đầu view");
    }
    { // lệnh gián tiếp đổi địa chỉ root
        D3D12_ROOT_PARAMETER p[3] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 1), par(D3D12_ROOT_PARAMETER_TYPE_SRV, 0), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *r = root_make(3, p); ID3D12PipelineState *s = cs_pso(r, hlsl("cbuffer C : register(b0) { uint k; }; ByteAddressBuffer t : register(t0); RWByteAddressBuffer u : register(u0); [numthreads(4, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u.Store(4 * id.x, t.Load(4 * id.x) + k); }", "cs_5_0")); if (!s) return;
        D3D12_INDIRECT_ARGUMENT_DESC ia[4] = {}; ia[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT; ia[0].Constant = { 0, 0, 1 }; ia[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW; ia[1].ShaderResourceView.RootParameterIndex = 1; ia[2].Type = D3D12_INDIRECT_ARGUMENT_TYPE_UNORDERED_ACCESS_VIEW; ia[2].UnorderedAccessView.RootParameterIndex = 2; ia[3].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
        D3D12_COMMAND_SIGNATURE_DESC cd = { 32, 4, ia, 0 }; ID3D12CommandSignature *cs = NULL; HRESULT hr = dev->CreateCommandSignature(&cd, r, ID(ID3D12CommandSignature, &cs)); check(SUCCEEDED(hr) && cs, "command signature đổi hằng, SRV, UAV ở root: %08lx", (unsigned long)hr);
        if (cs) { ID3D12Resource *u = uavbuf(256); UINT arg[25]; for (UINT i = 0; i < 3; i++) { UINT64 a = src->GetGPUVirtualAddress() + 400 * i, b = u->GetGPUVirtualAddress() + 32 * i; UINT *w = arg + 8 * i; w[0] = 1000 * (i + 1); memcpy(w + 1, &a, 8); memcpy(w + 3, &b, 8); w[5] = w[6] = w[7] = 1; } arg[24] = 2; ID3D12Resource *ab = upload(arg, sizeof arg);
            list->SetComputeRootSignature(r); list->SetPipelineState(s); list->ExecuteIndirect(cs, 3, ab, 0, ab, 96); barrier(u, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u, 0, 256); run(); check(word(rb, 1) == 1001 && word(rb, 11) == 2103 && word(rb, 16) == 0, "chạy hai trên ba lệnh, mỗi lệnh một buffer: %u %u %u", word(rb, 1), word(rb, 11), word(rb, 16));
            // tham số và bộ đếm do GPU ghi ngay trong danh sách đó, vào buffer riêng của GPU; sau lệnh gián tiếp còn một Dispatch thường dùng hằng cũ
            ID3D12Resource *g = defbuf(256, D3D12_RESOURCE_STATE_COPY_DEST), *u2 = uavbuf(256), *u3 = uavbuf(256); for (UINT i = 0; i < 3; i++) { UINT64 b = u2->GetGPUVirtualAddress() + 32 * i; memcpy(arg + 8 * i + 3, &b, 8); } ID3D12Resource *ab2 = upload(arg, sizeof arg);
            list->CopyBufferRegion(g, 0, ab2, 0, sizeof arg); barrier(g, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT); list->SetComputeRootSignature(r); list->SetPipelineState(s); list->SetComputeRoot32BitConstant(0, 7, 0); list->SetComputeRootShaderResourceView(1, src->GetGPUVirtualAddress()); list->SetComputeRootUnorderedAccessView(2, u3->GetGPUVirtualAddress());
            list->ExecuteIndirect(cs, 3, g, 0, g, 96); list->SetComputeRoot32BitConstant(0, 7, 0); list->SetComputeRootShaderResourceView(1, src->GetGPUVirtualAddress()); list->SetComputeRootUnorderedAccessView(2, u3->GetGPUVirtualAddress()); list->Dispatch(1, 1, 1);
            barrier(u2, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); barrier(u3, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, u2, 0, 256); list->CopyBufferRegion(rb, 256, u3, 0, 256); run();
            check(word(rb, 1) == 1001 && word(rb, 11) == 2103 && word(rb, 16) == 0, "tham số do GPU ghi: %u %u %u", word(rb, 1), word(rb, 11), word(rb, 16)); check(word(rb, 65) == 8 && word(rb, 67) == 10, "Dispatch đứng sau lệnh gián tiếp vẫn đúng: %u %u", word(rb, 65), word(rb, 67)); }
    }
    { // lệnh vẽ gián tiếp đổi vertex buffer
        D3D12_INDIRECT_ARGUMENT_DESC ia[2] = {}; ia[0].Type = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW; ia[1].Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW; D3D12_COMMAND_SIGNATURE_DESC cd = { 32, 2, ia, 0 }; ID3D12CommandSignature *cs = NULL; OK(dev->CreateCommandSignature(&cd, NULL, ID(ID3D12CommandSignature, &cs))); if (!cs) return;
        struct { D3D12_VERTEX_BUFFER_VIEW v; D3D12_DRAW_ARGUMENTS d; } arg[2] = { { { vbv.BufferLocation, vbv.SizeInBytes, vbv.StrideInBytes }, { 3, 1, 0, 0 } }, { { vbv.BufferLocation + 12 * vbv.StrideInBytes, 3 * vbv.StrideInBytes, vbv.StrideInBytes }, { 3, 1, 0, 0 } } }; ID3D12Resource *ab = upload(arg, sizeof arg);
        D3D12_ROOT_PARAMETER none[1]; ID3D12RootSignature *r0 = root_make(0, none); ID3D12PipelineState *tri = pso_make(r0, ps_color());
        clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->ExecuteIndirect(cs, 2, ab, 0, NULL, 0); grab(); color("tam giác thứ nhất từ vertex buffer trong tham số", px(8, 8), 0xff00ff00); color("tam giác thứ hai từ vertex buffer khác", px(56, 56), 0xffff00ff);
        ID3D12Resource *g = defbuf(sizeof arg, D3D12_RESOURCE_STATE_COPY_DEST); clear(0, 0, 0, 1); target(); list->CopyBufferRegion(g, 0, ab, 0, sizeof arg); barrier(g, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_QUERY_HEAP_DESC qdesc={D3D12_QUERY_HEAP_TYPE_OCCLUSION,1,0}; ID3D12QueryHeap *heap=NULL;
        OK(dev->CreateQueryHeap(&qdesc,ID(ID3D12QueryHeap,&heap)));
        ID3D12Resource *counts=readback(8);
        list->BeginQuery(heap,D3D12_QUERY_TYPE_OCCLUSION,0);
        list->ExecuteIndirect(cs, 1, g, 0, NULL, 0);
        list->EndQuery(heap,D3D12_QUERY_TYPE_OCCLUSION,0);
        list->ResolveQueryData(heap,D3D12_QUERY_TYPE_OCCLUSION,0,1,counts,0);
        list->IASetVertexBuffers(0, 1, &vbv); list->DrawInstanced(3, 1, 12, 0); grab(); color("vertex buffer trong tham số do GPU ghi", px(8, 8), 0xff00ff00); color("lệnh vẽ thường ngay sau nó", px(56, 56), 0xffff00ff);
        UINT64 *samples=NULL; OK(counts->Map(0,NULL,(void **)&samples));
        if (samples) { check(*samples>0,"ExecuteIndirect trong query"); counts->Unmap(0,NULL); }
        counts->Release(); heap->Release();
        D3D12_DRAW_ARGUMENTS *late; clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r0); list->SetPipelineState(tri); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->ExecuteIndirect(cs, 1, ab, 0, NULL, 0); ab->Map(0, NULL, (void **)&late); memcpy(late, &arg[1], sizeof arg[1]); grab(); color("tham số ghi sau lúc gọi, trước lúc chạy", px(56, 56), 0xffff00ff);
    }
    { // ba hàng đợi: compute ghi, chép sang nơi khác, đồ hoạ cộng thêm, nối nhau bằng fence, 40 vòng
        D3D12_ROOT_PARAMETER p[2] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 1), par(D3D12_ROOT_PARAMETER_TYPE_UAV, 0) }; ID3D12RootSignature *r = root_make(2, p); ID3D12PipelineState *s = cs_pso(r, hlsl("cbuffer C : register(b0) { uint k; }; RWByteAddressBuffer u : register(u0); [numthreads(64, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { u.Store(4 * id.x, u.Load(4 * id.x) * 3 + k); }", "cs_5_0")); if (!s) return;
        static const D3D12_COMMAND_LIST_TYPE ty[3] = { D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_LIST_TYPE_COPY, D3D12_COMMAND_LIST_TYPE_DIRECT }; ID3D12CommandQueue *q[3]; ID3D12CommandAllocator *a[3]; ID3D12GraphicsCommandList *l[3]; ID3D12Fence *f = NULL; OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &f)));
        for (int k = 0; k < 3; k++) { D3D12_COMMAND_QUEUE_DESC qd = {}; qd.Type = ty[k]; OK(dev->CreateCommandQueue(&qd, ID(ID3D12CommandQueue, &q[k]))); OK(dev->CreateCommandAllocator(ty[k], ID(ID3D12CommandAllocator, &a[k]))); OK(dev->CreateCommandList(0, ty[k], a[k], NULL, ID(ID3D12GraphicsCommandList, &l[k]))); }
        ID3D12Resource *x = uavbuf(65536), *y = uavbuf(65536); UINT64 v = 0; for (int k = 0; k < 3; k += 2) { ID3D12Resource *t = k ? y : x; l[k]->SetComputeRootSignature(r); l[k]->SetPipelineState(s); l[k]->SetComputeRoot32BitConstant(0, k ? 7 : 5, 0); l[k]->SetComputeRootUnorderedAccessView(1, t->GetGPUVirtualAddress()); l[k]->Dispatch(256, 1, 1); } l[1]->CopyResource(y, x); for (int k = 0; k < 3; k++) l[k]->Close();
        UINT want = 0, last = 0; for (int n = 0; n < 40; n++) { want = want * 3 + 5; last = want * 3 + 7; for (int k = 0; k < 3; k++) { if (v) q[k]->Wait(f, v); ID3D12CommandList *c = l[k]; q[k]->ExecuteCommandLists(1, &c); q[k]->Signal(f, ++v); } }
        HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL); f->SetEventOnCompletion(v, ev); bool done = WaitForSingleObject(ev, 60000) == WAIT_OBJECT_0; barrier(y, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE); list->CopyBufferRegion(rb, 0, y, 61440, 4096); run(); check(done && word(rb, 0) == last && word(rb, 1023) == last, "40 vòng compute, chép, đồ hoạ trên ba hàng đợi: %u cần %u", word(rb, 0), last); CloseHandle(ev);
    }
    { // heap: chưa đặt gì thì chưa tốn; hai buffer chồng một chỗ thì thấy cùng dữ liệu; Evict rồi MakeResident không mất dữ liệu
        D3D12_HEAP_DESC hd = {}; hd.SizeInBytes = 64 << 20; hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT; hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS; ID3D12Heap *h = NULL; OK(dev->CreateHeap(&hd, ID(ID3D12Heap, &h))); if (!h) return; ID3D12Resource *a = NULL, *b = NULL; D3D12_RESOURCE_DESC bd = bufdesc(4096, D3D12_RESOURCE_FLAG_NONE);
        OK(dev->CreatePlacedResource(h, 1 << 20, &bd, D3D12_RESOURCE_STATE_COPY_DEST, NULL, ID(ID3D12Resource, &a))); OK(dev->CreatePlacedResource(h, 1 << 20, &bd, D3D12_RESOURCE_STATE_COPY_SOURCE, NULL, ID(ID3D12Resource, &b))); if (!a || !b) return; list->CopyBufferRegion(a, 0, src, 0, 4096); D3D12_RESOURCE_BARRIER ba = {}; ba.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING; ba.Aliasing.pResourceBefore = a; ba.Aliasing.pResourceAfter = b; list->ResourceBarrier(1, &ba); list->CopyBufferRegion(rb, 0, b, 0, 4096); run(); check(word(rb, 1) == 1 && word(rb, 1023) == 1023, "hai buffer chồng nhau trong heap thấy cùng dữ liệu: %u %u", word(rb, 1), word(rb, 1023));
        // Heap còn mở sau khi đã dùng: đặt tiếp một buffer phủ cả vùng cũ.
        ID3D12Resource *wide = NULL;
        D3D12_RESOURCE_DESC big = bufdesc(17 << 20);
        OK(dev->CreatePlacedResource(h,0,&big,D3D12_RESOURCE_STATE_COPY_SOURCE,NULL,ID(ID3D12Resource,&wide)));
        if (wide) {
            ba.Aliasing.pResourceBefore=b; ba.Aliasing.pResourceAfter=wide;
            list->ResourceBarrier(1,&ba);
            list->CopyBufferRegion(rb,0,wide,1<<20,4096);
            ba.Aliasing.pResourceBefore=wide; ba.Aliasing.pResourceAfter=b;
            list->ResourceBarrier(1,&ba); run();
            check(word(rb,1023)==1023,"đặt vắt khúc sau khi đã ghi");
            wide->Release();
        }
        ID3D12Heap *closed = NULL;
        OK(dev->CreateHeap(&hd, ID(ID3D12Heap,&closed)));
        if (closed) {
            ID3D12Resource *left=NULL, *right=NULL;
            D3D12_RESOURCE_DESC span=bufdesc(131072);
            OK(dev->CreatePlacedResource(closed,16<<20,&bd,D3D12_RESOURCE_STATE_COPY_SOURCE,NULL,ID(ID3D12Resource,&right)));
            OK(dev->CreatePlacedResource(closed,(16<<20)-65536,&span,D3D12_RESOURCE_STATE_COPY_DEST,NULL,ID(ID3D12Resource,&left)));
            closed->Release();
            if (left && right) {
                list->CopyBufferRegion(left,65536,src,0,4096);
                ba.Aliasing.pResourceBefore=left; ba.Aliasing.pResourceAfter=right;
                list->ResourceBarrier(1,&ba);
                list->CopyBufferRegion(rb,0,right,0,4096); run();
                check(word(rb,1)==1 && word(rb,1023)==1023,"chồng một phần qua biên 16 MB sau khi thả heap");
            }
            if (left) left->Release();
            if (right) right->Release();
        }
        ID3D12Pageable *pg[2] = { h, src }; ID3D12Device1 *d1 = NULL; dev->QueryInterface(ID(ID3D12Device1, &d1)); D3D12_RESIDENCY_PRIORITY pr[2] = { D3D12_RESIDENCY_PRIORITY_HIGH, D3D12_RESIDENCY_PRIORITY_LOW }; HRESULT e0 = d1 ? d1->SetResidencyPriority(2, pg, pr) : E_FAIL, e1 = dev->Evict(2, pg), e2 = dev->MakeResident(2, pg); list->CopyBufferRegion(rb, 0, b, 2048, 2048); run(); check(!e0 && !e1 && !e2 && word(rb, 0) == 512, "SetResidencyPriority, Evict, MakeResident giữ nguyên dữ liệu: %08lx %08lx %08lx %u", (unsigned long)e0, (unsigned long)e1, (unsigned long)e2, word(rb, 0));
    }
}
static void t_bench(void) {
    printf("Đo\n"); int npso = 5000, ndraw = 10000; if (const char *e = getenv("D12_PSO")) npso = atoi(e);
    D3D12_DESCRIPTOR_RANGE ur = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0 }; D3D12_ROOT_PARAMETER p[2] = { par(D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, 0, 4), table(&ur) }; ID3D12RootSignature *r = root_make(2, p);
    std::vector<ID3D12PipelineState *> ps(npso); std::vector<std::vector<BYTE>> code(200); for (int i = 0; i < 200; i++) code[i] = ps_const(i / 200.f, 1, 0.5f);
    // 200 shader, 5 kiểu cắt mặt và trộn: 1.000 pipeline khác nhau, mỗi cái tạo 5 lần, như các game dùng nhiều material giống nhau
    double t0 = ms_now(), worst = 0; for (int i = 0; i < npso; i++) { double a = ms_now(); int k = i % 1000; ps[i] = pso_make(r, code[k % 200], (k / 200) == 4, 1, (D3D12_CULL_MODE)(1 + k / 200 % 3), (k / 200) == 3); double d = ms_now() - a; if (d > worst) worst = d; } double t1 = ms_now();
    clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r); for (int i = 0; i < npso && i < 1000; i++) if (i / 200 != 4) { list->SetPipelineState(ps[i]); list->DrawInstanced(3, 1, 0, 0); } double t2 = ms_now(); grab();
    printf("  %d PSO: CreatePipelineState %.0f ms (%.1f us mỗi cái, lâu nhất %.2f ms), dùng hết lần đầu %.0f ms\n", npso, t1 - t0, (t1 - t0) * 1000 / npso, worst, t2 - t1);
    ID3D12Resource *cb = upload(NULL, 65536); (void)cb; D3D12_VERTEX_BUFFER_VIEW v2 = vbv; UINT kc[4] = { 0, 0, 0, 0 };
    for (int kind = 0; kind < 2; kind++) { double best = 1e9, sum = 1e9; for (int f = 0; f < 8; f++) { // kiểu 0: đặt lại mọi trạng thái y như cũ trước từng lệnh vẽ (hay gặp ở game chuyển từ D3D11). Kiểu 1: chỉ đổi hằng
        clear(0, 0, 0, 1); target(); D3D12_VIEWPORT vp = { 0, 0, 1, 1, 0, 1 }; list->RSSetViewports(1, &vp); list->SetGraphicsRootSignature(r); list->SetDescriptorHeaps(1, &views); list->SetPipelineState(ps[0]); double a = ms_now();
        for (int i = 0; i < ndraw; i++) { if (!kind) { list->SetPipelineState(ps[0]); list->SetGraphicsRootSignature(r); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->IASetVertexBuffers(0, 1, &v2); list->SetGraphicsRootDescriptorTable(1, gat(20)); list->RSSetViewports(1, &vp); } else kc[0] = i; list->SetGraphicsRoot32BitConstants(0, 4, kc, 0); list->DrawInstanced(3, 1, 0, 0); }
        double b = ms_now() - a; if (b < best) best = b; double g0 = ms_now(); grab(); g0 = ms_now() - g0; if (g0 < sum) sum = g0; } printf("  %d lệnh vẽ, %s: ghi %.2f us mỗi lệnh, chạy %.1f ms\n", ndraw, kind ? "chỉ đổi hằng" : "đặt lại trạng thái y như cũ", best * 1000 / ndraw, sum); }
    { // 64 danh sách nhỏ mỗi khung, nộp từng cái
        enum { N = 64 }; ID3D12CommandAllocator *aa[N]; ID3D12GraphicsCommandList *ll[N]; for (int i = 0; i < N; i++) { dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &aa[i])); dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, aa[i], NULL, ID(ID3D12GraphicsCommandList, &ll[i])); ll[i]->Close(); }
        double cpu = 1e9, all = 1e9; int F = 30; for (int f = 0; f < F; f++) { double w0 = ms_now(); for (int i = 0; i < N; i++) { aa[i]->Reset(); ll[i]->Reset(aa[i], NULL); const float c[4] = { 0, i / 64.f, 0, 1 }; ll[i]->ClearRenderTargetView(rat(0), c, 0, NULL); ll[i]->Close(); } double a = ms_now(); for (int i = 0; i < N; i++) { ID3D12CommandList *x = ll[i]; queue->ExecuteCommandLists(1, &x); } queue->Signal(fence, ++mark); a = ms_now() - a; if (a < cpu) cpu = a; wait(mark); w0 = ms_now() - w0; if (w0 < all) all = w0; }
        printf("  %d lần ExecuteCommandLists nhỏ mỗi khung: gọi mất %.0f us, cả khung %.2f ms\n", N, cpu * 1000, all); for (int i = 0; i < N; i++) { ll[i]->Release(); aa[i]->Release(); } }
    { // chép descriptor: 2.000 dải rời, mỗi dải 4 ô, lặp lại y như cũ và đổi luôn phiên
        ID3D12DescriptorHeap *big = heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 8192, true), *src = heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 16, false); D3D12_CPU_DESCRIPTOR_HANDLE sh = src->GetCPUDescriptorHandleForHeapStart(), bh = big->GetCPUDescriptorHandleForHeapStart(); for (int i = 0; i < 16; i++) { D3D12_CONSTANT_BUFFER_VIEW_DESC cd = { cb->GetGPUVirtualAddress() + i * 256, 256 }; D3D12_CPU_DESCRIPTOR_HANDLE h = { sh.ptr + i * vstep }; dev->CreateConstantBufferView(&cd, h); }
        std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> ds(2000), ss(2000); std::vector<UINT> n(2000, 4); for (int k = 0; k < 2; k++) { double best = 1e9; for (int f = 0; f < 10; f++) { for (int i = 0; i < 2000; i++) { ds[i].ptr = bh.ptr + i * 4 * vstep; ss[i].ptr = sh.ptr + ((i + (k ? f : 0)) & 3) * 4 * vstep; } double a = ms_now(); dev->CopyDescriptors(2000, ds.data(), n.data(), 2000, ss.data(), n.data(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); a = ms_now() - a; if (a < best) best = a; } printf("  chép 8000 descriptor, %s: %.0f ns mỗi ô\n", k ? "nội dung đổi" : "nội dung y như cũ", best * 1e6 / 8000); } }
    { // cùng một đích, giữa các lệnh vẽ có rào cho tài nguyên khác (ghi xong từ trước): 200 rào mỗi khung, ảnh 1024 x 1024
        ID3D12Resource *big = make(texdesc(1024, 1024, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET); dev->CreateRenderTargetView(big, NULL, rat(6)); ID3D12Resource *bf = make(bufdesc(65536), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST); double sum = 0;
        for (int f = 0; f < 10; f++) { clear(0, 0, 0, 1, 6); list->CopyBufferRegion(bf, 0, cb, 0, 65536); target(NULL, 6); list->SetGraphicsRootSignature(r); list->SetPipelineState(ps[0]); for (int i = 0; i < 200; i++) { D3D12_RESOURCE_STATES A = D3D12_RESOURCE_STATE_COPY_DEST, B = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, C = D3D12_RESOURCE_STATE_INDEX_BUFFER; barrier(bf, i ? (D3D12_RESOURCE_STATES)(B | C) : A, i == 199 ? A : (D3D12_RESOURCE_STATES)(B | C)); list->DrawInstanced(3, 1, 0, 0); } double a = ms_now(); run(); a = ms_now() - a; if (!f || a < sum) sum = a; }
        printf("  200 lệnh vẽ xen 200 rào, ảnh 1024: %.2f ms mỗi khung\n", sum); }
}
// 6 mặt x 3 mip BC3, có đệm hàng ở mip cuối. Reset allocator giữa nạp và đọc.
#include "../tests/nap_d12.inc"
static void t_bc_file(void) {
    static BYTE bytes[6*22528];
    for (UINT i=0; i<sizeof bytes; i++) bytes[i]=(BYTE)(i*37+(i>>8));
    const DXGI_FORMAT fmt=DXGI_FORMAT_BC3_UNORM;
    auto t=make(texdesc(128,128,fmt,D3D12_RESOURCE_FLAG_NONE,6,3),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
    auto src=upload(bytes,sizeof bytes), dst=readback(sizeof bytes);
    if (!t || !src || !dst) return;
    D3D12_TEXTURE_COPY_LOCATION a={}, b={};
    a.pResource=t; a.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    b.pResource=src; b.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    const UINT base[]={0,16384,20480};
    for (UINT i=0; i<18; i++) {
        UINT w=128>>(i%3);
        a.SubresourceIndex=i;
        b.PlacedFootprint.Offset=(i/3)*22528+base[i%3];
        b.PlacedFootprint.Footprint={fmt,w,w,1,w==128 ? 512u : 256u};
        list->CopyTextureRegion(&a,0,0,0,&b,NULL);
    }
    barrier(t,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    run();
    for (int pass=0; pass<2; pass++) {
        if (pass) {
            barrier(t,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
            a.SubresourceIndex=17;
            b.PlacedFootprint.Offset=0;
            b.PlacedFootprint.Footprint={fmt,128,128,1,512};
            D3D12_BOX box={4,4,0,16,12,1};
            list->CopyTextureRegion(&a,8,12,0,&b,&box);
            for (UINT y=0; y<2; y++)
                memcpy(bytes+5*22528+20480+(y+3)*256+32,bytes+(y+1)*512+16,48);
            barrier(t,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
        }
        for (UINT i=0; i<18; i++) {
            UINT w=128>>(i%3);
            tex_out(t,i,dst,(i/3)*22528+base[i%3],w,w,w==128 ? 512 : 256,fmt);
        }
        run();
        BYTE *map=NULL;
        bool same=OK(dst->Map(0,NULL,(void **)&map)) && map;
        for (UINT i=0; same && i<18; i++) {
            UINT w=128>>(i%3);
            for (UINT y=0; same && y<w/4; y++) {
                UINT off=(i/3)*22528+base[i%3]+y*(w==128 ? 512 : 256);
                same=!memcmp(bytes+off,map+off,w*4);
            }
        }
        if (map) dst->Unmap(0,NULL);
        check(same,"BC cube 6 lớp 3 mip đúng từng byte, lượt %d",pass);
    }
    t->Release(); src->Release(); dst->Release();
}
static void t_bc(void) { // ảnh nén BC: nạp từng mức, vùng con, đọc ngược, BC <-> UINT, view sRGB. Trên GPU không có BC thì cũng phải ra y như vậy
    printf("Ảnh nén BC\n"); static const struct { DXGI_FORMAT f, u; UINT b; BYTE d[16]; UINT want; const char *n; } k[] = {
        { DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_R32G32_UINT, 8, { 0x00, 0xf8, 0x1f, 0x00, 0, 0, 0, 0 }, 0xff0000ff, "BC1" }, { DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_R32G32B32A32_UINT, 16, { 0x80, 0x80, 0, 0, 0, 0, 0, 0, 0xe0, 0x07, 0xe0, 0x07 }, 0x8000ff00, "BC3" },
        { DXGI_FORMAT_BC4_UNORM, DXGI_FORMAT_R32G32_UINT, 8, { 200, 200 }, 0xff0000c8, "BC4" }, { DXGI_FORMAT_BC5_UNORM, DXGI_FORMAT_R32G32B32A32_UINT, 16, { 200, 200, 0, 0, 0, 0, 0, 0, 100, 100 }, 0xff0064c8, "BC5" },
        { DXGI_FORMAT_BC7_UNORM, DXGI_FORMAT_R32G32B32A32_UINT, 16, { 0x40, 0xc0, 0x1f, 0xf0, 0x07, 0, 0, 0xfe }, 0, "BC7" } }; // BC7 chế độ 6: giá trị cần lấy từ chính nó, chỉ so byte
    D3D12_DESCRIPTOR_RANGE rg = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0 }; D3D12_ROOT_PARAMETER p[1] = { table(&rg) }; D3D12_STATIC_SAMPLER_DESC ss = {}; ss.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT; ss.AddressU = ss.AddressV = ss.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP; ss.MaxLOD = 100; ID3D12RootSignature *r = root_make(1, p, 1, &ss); ID3D12PipelineState *s = compile ? pso_make(r, hlsl("Texture2D t : register(t0); SamplerState q : register(s0); float4 main(float4 h : SV_Position, float4 c : COLOR) : SV_Target { return h.x < 32 ? t.SampleLevel(q, c.xy, 0) : t.SampleLevel(q, c.xy, 2); }", "ps_5_0")) : NULL;
    if (s) {
        const DXGI_FORMAT fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
        UINT data[192]={};
        data[0]=data[1]=data[64]=data[65]=0xff0000ff;
        data[128]=0xff00ff00;
        auto up=upload(data,sizeof data);
        auto t=make(texdesc(2,2,fmt,D3D12_RESOURCE_FLAG_NONE,1,2),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        if (up && t) {
            for (UINT i=0;i<2;i++) {
                D3D12_TEXTURE_COPY_LOCATION dst={},src={};
                dst.pResource=t; dst.SubresourceIndex=i;
                src.pResource=up; src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                src.PlacedFootprint.Offset=512*i;
                src.PlacedFootprint.Footprint={fmt,2u>>i,2u>>i,1,256};
                list->CopyTextureRegion(&dst,0,0,0,&src,NULL);
            }
            barrier(t,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            D3D12_SHADER_RESOURCE_VIEW_DESC v={}; v.Format=fmt; v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels=2;
            for (UINT i=0;i<2;i++) {
                v.Texture2D.ResourceMinLODClamp=(float)i;
                dev->CreateShaderResourceView(t,&v,vat(56));
                clear(0,0,0,1); target(); list->SetGraphicsRootSignature(r); list->SetPipelineState(s);
                list->SetDescriptorHeaps(1,&views); list->SetGraphicsRootDescriptorTable(0,gat(56));
                list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                list->IASetVertexBuffers(0,1,&vbv); list->DrawInstanced(6,1,15,0); grab();
                color("ResourceMinLODClamp",px(10,20),data[128*i]);
            }
        }
        if (up) up->Release();
        if (t) t->Release();
    }
    for (auto &e : k) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT fs = {}; fs.Format = e.f; dev->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &fs, sizeof fs); check((fs.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D) && (fs.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE), "%s: CheckFeatureSupport báo có", e.n);
        D3D12_RESOURCE_DESC d = texdesc(64, 32, e.f, D3D12_RESOURCE_FLAG_NONE, 1, 4); D3D12_PLACED_SUBRESOURCE_FOOTPRINT f[4]; UINT rows[4]; UINT64 rs[4], total; dev->GetCopyableFootprints(&d, 0, 4, 0, f, rows, rs, &total); check(rows[0] == 8 && rs[0] == 16 * e.b && f[0].Footprint.RowPitch == 256 && rows[3] == 1 && rs[3] == 2 * e.b, "%s: footprint theo khối", e.n);
        ID3D12Resource *up = upload(NULL, total), *t = make(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST), *rb = readback(total * 2 + 65536); BYTE *m; if (!t || !OK(up->Map(0, NULL, (void **)&m))) continue;
        for (UINT q = 0; q < 4; q++) for (UINT y = 0; y < rows[q]; y++) for (UINT x = 0; x < rs[q] / e.b; x++) { BYTE *w = m + f[q].Offset + y * f[q].Footprint.RowPitch + x * e.b; memcpy(w, e.d, e.b); }
        for (UINT q = 0; q < 4; q++) { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t; a.SubresourceIndex = q; b.pResource = up; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint = f[q]; list->CopyTextureRegion(&a, 0, 0, 0, &b, NULL); }
        // chép sang ảnh UINT, đổi một khối, chép vùng con ngược lại vào ảnh BC
        ID3D12Resource *u = make(texdesc(16, 8, e.u), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST); barrier(t, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = u; b.pResource = t; list->CopyTextureRegion(&a, 0, 0, 0, &b, NULL); }
        barrier(u, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); ID3D12Resource *t2 = make(d, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST); { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t2; b.pResource = u; list->CopyTextureRegion(&a, 0, 0, 0, &b, NULL); a.SubresourceIndex = 2; D3D12_BOX bx = { 2, 1, 0, 6, 3, 1 }; list->CopyTextureRegion(&a, 0, 0, 0, &b, &bx); }
        barrier(t2, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE); D3D12_PLACED_SUBRESOURCE_FOOTPRINT o = f[0]; { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = rb; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint = o; b.pResource = t2; list->CopyTextureRegion(&a, 0, 0, 0, &b, NULL); }
        barrier(t, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); barrier(t2, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE); dev->CreateShaderResourceView(t, NULL, vat(56)); dev->CreateShaderResourceView(t2, NULL, vat(57));
        UINT got[4] = { 0 }; for (int j = 0; j < 2 && s; j++) { clear(0, 0, 0, 1); target(); list->SetGraphicsRootSignature(r); list->SetPipelineState(s); list->SetDescriptorHeaps(1, &views); list->SetGraphicsRootDescriptorTable(0, gat(56 + j)); list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->IASetVertexBuffers(0, 1, &vbv); list->DrawInstanced(6, 1, 15, 0); grab(); run(); got[j * 2] = px(10, 20); got[j * 2 + 1] = px(50, 40); }
        if (!s) run(); BYTE *q; int wrong = 0; OK(rb->Map(0, NULL, (void **)&q)); for (UINT y = 0; y < 8; y++) for (UINT x = 0; x < 16; x++) wrong += memcmp(q + y * 256 + x * e.b, e.d, e.b) != 0; check(!wrong, "%s: qua ảnh UINT rồi đọc ngược đúng byte: %d khối sai", e.n, wrong);
        if (s && e.want) { check(near8(got[0], e.want) && near8(got[1], e.want), "%s: lấy mẫu mức 0 và 2: %08x %08x cần %08x", e.n, got[0], got[1], e.want); check(near8(got[2], e.want) && near8(got[3], e.want), "%s: ảnh chép từ UINT: %08x %08x", e.n, got[2], got[3]); } else if (s) check(got[0] == got[1] && got[0] == got[2] && got[0] == got[3], "%s: bốn chỗ như nhau: %08x %08x %08x %08x", e.n, got[0], got[1], got[2], got[3]);
        t->Release(); t2->Release(); u->Release(); up->Release(); rb->Release();
    }
}
static void t_reuse(void) { // danh sách lệnh ghi lại ngay sau khi nộp, bộ cấp Reset trước hay sau danh sách, danh sách bị bỏ giữa chừng: mỗi lượt chép phải ra đúng số của nó
    enum { N = 600, L = 5 }; printf("Dùng lại command buffer\n"); static UINT src[N]; for (UINT i = 0; i < N; i++) src[i] = i * 2654435761u + 7; ID3D12Resource *up = upload(src, sizeof src), *rb = readback(sizeof src);
    ID3D12CommandAllocator *a[L]; ID3D12GraphicsCommandList *l[L]; bool ok = true;
    for (UINT k = 0; k < L; k++) { OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &a[k]))); OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a[k], NULL, ID(ID3D12GraphicsCommandList, &l[k]))); }
    for (UINT i = 0; i < N; i++) {
        UINT k = i % L; l[k]->CopyBufferRegion(rb, i * 4ull, up, i * 4ull, 4); ok &= SUCCEEDED(l[k]->Close()); ID3D12CommandList *x = l[k]; queue->ExecuteCommandLists(1, &x); queue->Signal(fence, ++mark);
        if (i % 41 == 40) { // mọi việc xong: bộ cấp về đầu trước, danh sách mở lại sau
            wait(mark); ok &= SUCCEEDED(a[k]->Reset());
        } else if (i % 97 == 50) { // bỏ hẳn danh sách ngay lúc GPU có thể còn đang chạy nó, rồi tạo cái khác trên cùng bộ cấp
            l[k]->Release(); ok &= SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a[k], NULL, ID(ID3D12GraphicsCommandList, &l[k]))); continue;
        }
        ok &= SUCCEEDED(l[k]->Reset(a[k], NULL)); // cùng bộ cấp chưa Reset: lệnh cũ còn trên GPU không được hỏng
    }
    wait(mark); check(ok, "mọi lần Reset, Close đều được"); UINT *m = NULL, bad_at = N; if (OK(rb->Map(0, NULL, (void **)&m))) { for (UINT i = 0; i < N; i++) if (m[i] != src[i]) { bad_at = i; break; } rb->Unmap(0, NULL); } check(bad_at == N, "%d lượt chép qua %d danh sách, sai đầu tiên ở %u", (int)N, (int)L, bad_at);
    ID3D12CommandAllocator *z = NULL; dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &z)); ok = z != NULL; for (UINT k = 0; k < L; k++) { l[k]->Close(); ok &= SUCCEEDED(l[k]->Reset(z, NULL)) && SUCCEEDED(l[k]->Close()); a[k]->Release(); } check(ok, "danh sách chuyển sang bộ cấp khác, bộ cấp cũ bỏ đi"); for (UINT k = 0; k < L; k++) l[k]->Release(); z->Release(); up->Release(); rb->Release();
}
static void t_burst(void) { // cả trăm danh sách cùng lúc rồi vắng hẳn rồi lại đông: engine hủy bớt command buffer nghỉ (mem.lenhdu), lượt sau vẫn phải ra đúng số
    enum { L = 80 }; printf("Đông rồi vắng\n"); static UINT src[L * 2]; for (UINT i = 0; i < L * 2; i++) src[i] = i * 2246822519u + 3; ID3D12Resource *up = upload(src, sizeof src), *rb = readback(sizeof src); ID3D12CommandAllocator *a[L]; ID3D12GraphicsCommandList *l[L]; bool ok = true;
    for (UINT k = 0; k < L; k++) { ok &= SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &a[k]))) && SUCCEEDED(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a[k], NULL, ID(ID3D12GraphicsCommandList, &l[k]))); if (!ok) break; l[k]->Close(); a[k]->Reset(); }
    for (UINT r = 0; ok && r < 2; r++) {
        ID3D12CommandList *x[L]; for (UINT k = 0; k < L; k++) { ok &= SUCCEEDED(l[k]->Reset(a[k], NULL)); l[k]->CopyBufferRegion(rb, (r * L + k) * 4ull, up, (r * L + k) * 4ull, 4); ok &= SUCCEEDED(l[k]->Close()); x[k] = l[k]; }
        queue->ExecuteCommandLists(L, x); queue->Signal(fence, ++mark); wait(mark); for (UINT k = 0; k < L; k++) ok &= SUCCEEDED(a[k]->Reset());
        for (UINT i = 0; !r && i < 150; i++) { ok &= SUCCEEDED(l[0]->Reset(a[0], NULL)); l[0]->CopyBufferRegion(rb, 0, up, 0, 4); ok &= SUCCEEDED(l[0]->Close()); queue->ExecuteCommandLists(1, x); queue->Signal(fence, ++mark); wait(mark); a[0]->Reset(); Sleep(10); }
    }
    UINT *m = NULL, bad_at = L * 2; if (OK(rb->Map(0, NULL, (void **)&m))) { for (UINT i = 0; i < L * 2; i++) if (m[i] != src[i]) { bad_at = i; break; } rb->Unmap(0, NULL); } check(ok && bad_at == L * 2, "hai đợt %d danh sách, giữa là quãng vắng, sai đầu tiên ở %u", (int)L, bad_at);
    for (UINT k = 0; ok && k < L; k++) { l[k]->Release(); a[k]->Release(); }
}

#include "canh_thu.h"
static int scene_test12(bool compute,bool varying = false) {
    using namespace SceneTest;
    HMODULE lib = LoadLibraryA("d3dcompiler_47.dll");
    compile = lib ? (CompileFn)(void *)GetProcAddress(lib,"D3DCompile") : NULL;
    auto swap = chain(queue,compute);
    if (!compile || !swap) return 1;
    auto vs = hlsl(varying ? varyingVS : perspective,"vs_5_0"), plane = hlsl(flat,"vs_5_0");
    auto simple = root_make(0,NULL);
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0 };
    auto param = table(&range);
    auto sampled = root_make(1,&param);
    auto pipeline = [&](const char *shader,bool z,bool blend,bool read) {
        return pso_make(read ? sampled : simple,hlsl(shader,"ps_5_0"),z,1,
                        D3D12_CULL_MODE_NONE,blend,z ? &vs : &plane);
    };
    auto scene = pipeline(varying ? varyingPS : paint,true,false,false), letters = pipeline(glyph,false,false,false);
    auto effect = pipeline(post,false,false,true), overlay = pipeline(hud,false,true,true);
    ID3D12RootSignature *computeRoot = NULL;
    ID3D12PipelineState *dispatch = NULL;
    if (compute) {
        D3D12_DESCRIPTOR_RANGE resources[] = {range,{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,1}};
        auto pair = table(resources,2);
        computeRoot = root_make(1,&pair);
        dispatch = cs_pso(computeRoot,hlsl(
            "Texture2D<float4> src:register(t0);RWTexture2D<float4> dst:register(u0);"
            "[numthreads(8,8,1)] void main(uint3 id:SV_DispatchThreadID){uint w,h;"
            "src.GetDimensions(w,h);if(id.x<w && id.y<h) dst[id.xy]=src.Load(int3(id.xy,0));}","cs_5_0"));
        if (!computeRoot || !dispatch) return 1;
    }
    auto shadowPass = pso_make(simple,{},true,1,D3D12_CULL_MODE_NONE,false,&vs);
    if (!scene || !letters || !effect || !overlay || !shadowPass) return 1;
    const auto rtState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    const auto sampleState = compute ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    auto color = [](UINT w,UINT h,UINT slot) {
        auto t = make(texdesc(w,h,format,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),
                      D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (t) dev->CreateRenderTargetView(t,NULL,rat(slot));
        return t;
    };
    auto depth = [](UINT w,UINT h,D3D12_CPU_DESCRIPTOR_HANDLE slot) {
        auto t = make(texdesc(w,h,DXGI_FORMAT_D32_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL),
                      D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        if (t) dev->CreateDepthStencilView(t,NULL,slot);
        return t;
    };
    auto shadowSlot = dc;
    shadowSlot.ptr += dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    auto mainZ = depth(SceneWidth,H,dc), shadow = depth(64,64,shadowSlot);
    auto mainRT = color(SceneWidth,H,1), map = color(64,64,2), atlas = color(16,16,3);
    auto pixels = readback(SceneWidth*H*4);
    if (!mainZ || !shadow || !mainRT || !map || !atlas || !pixels) return 1;
    dev->CreateShaderResourceView(mainRT,NULL,vat(0));
    dev->CreateShaderResourceView(atlas,NULL,vat(1));
    auto bind = [](UINT slot,UINT w,UINT h,const D3D12_CPU_DESCRIPTOR_HANDLE *z) {
        auto view = rat(slot);
        D3D12_VIEWPORT vp = {0,0,(float)w,(float)h,0,1};
        D3D12_RECT rect = {0,0,(LONG)w,(LONG)h};
        list->RSSetViewports(1,&vp); list->RSSetScissorRects(1,&rect);
        list->OMSetRenderTargets(slot ? 1 : 0,slot ? &view : NULL,FALSE,z);
        if (z) list->ClearDepthStencilView(*z,D3D12_CLEAR_FLAG_DEPTH,1,0,0,NULL);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    };
    for (int i = 0; i < N; i++) {
        ID3D12Resource *out = NULL;
        if (!OK(swap->GetBuffer(swap->GetCurrentBackBufferIndex(),ID(ID3D12Resource,&out)))) return 1;
        const auto desc = out->GetDesc();
        if (desc.Width != SceneWidth || desc.Height != H ||
            (compute && !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))) {
            check(false,"backbuffer %ux%u flags=%x",(UINT)desc.Width,desc.Height,(UINT)desc.Flags);
            out->Release();
            return 1;
        }
        dev->CreateRenderTargetView(out,NULL,rat(4));
        list->SetGraphicsRootSignature(simple);
        if (!i) {
            bind(3,16,16,NULL); list->SetPipelineState(letters); list->DrawInstanced(3,1,0,0);
            barrier(atlas,rtState,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        list->SetPipelineState(shadowPass);
        bind(0,64,64,&shadowSlot); list->DrawInstanced(3,1,0,0);
        list->SetPipelineState(letters);
        bind(2,64,64,NULL); list->DrawInstanced(3,1,0,0);
        list->SetPipelineState(scene);
        bind(1,SceneWidth,H,&dc);
        const float black[4] = {0,0,0,1};
        list->ClearRenderTargetView(rat(1),black,0,NULL);
        for (int j = 0; j < 4; j++) list->DrawInstanced(3,1,0,0);
        barrier(mainRT,rtState,sampleState);
        list->SetDescriptorHeaps(1,&views);
        if (compute) {
            dev->CreateShaderResourceView(mainRT,NULL,vat(2));
            dev->CreateUnorderedAccessView(out,NULL,NULL,vat(3));
            barrier(out,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            list->SetComputeRootSignature(computeRoot);
            list->SetComputeRootDescriptorTable(0,gat(2));
            list->SetPipelineState(dispatch);
            list->Dispatch((SceneWidth+7)/8,(H+7)/8,1);
            barrier(out,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,rtState);
        } else barrier(out,D3D12_RESOURCE_STATE_PRESENT,rtState);
        bind(4,SceneWidth,H,NULL);
        list->SetGraphicsRootSignature(sampled);
        if (!compute) {
            list->SetGraphicsRootDescriptorTable(0,gat(0));
            list->SetPipelineState(effect); list->DrawInstanced(3,1,0,0);
        }
        D3D12_RECT box = {32,32,48,48};
        list->RSSetScissorRects(1,&box);
        list->SetGraphicsRootDescriptorTable(0,gat(1));
        list->SetPipelineState(overlay); list->DrawInstanced(3,1,0,0);
        barrier(mainRT,sampleState,rtState);
        if (i == N-1) {
            barrier(out,rtState,D3D12_RESOURCE_STATE_COPY_SOURCE);
            tex_out(out,0,pixels,0,SceneWidth,H,SceneWidth*4,format);
            barrier(out,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PRESENT);
        } else barrier(out,rtState,D3D12_RESOURCE_STATE_PRESENT);
        run();
        out->Release();
        if (swap->Present(0,0) != S_OK) return 1;
    }
    void *data = NULL;
    if (OK(pixels->Map(0,NULL,&data))) { verify(data,SceneWidth*4); pixels->Unmap(0,NULL); }
    return bad != 0;
}

static int dispatch_test() {
    const UINT count = 97;
    UINT values[count];
    for (UINT i = 0; i < count; i++) values[i] = 0xac000000u + i;
    ID3D12Resource *src = upload(values, sizeof values), *dst = readback(sizeof values);
    ID3D12Fence *gate = NULL, *step = NULL;
    if (!src || !dst || !OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &gate))) ||
        !OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &step)))) return 1;
    OK(queue->Wait(gate, 1));
    for (UINT i = 0; i < count; i++) {
        if (i && !OK(list->Reset(al, NULL))) return 1;
        list->CopyBufferRegion(dst, i * 4, src, i * 4, 4);
        if (!OK(list->Close())) return 1;
        ID3D12CommandList *cmd = list;
        queue->ExecuteCommandLists(1, &cmd);
        OK(queue->Signal(step, i + 1));
    }
    list->Release();
    check(step->GetCompletedValue() == 0, "Wait giữ cả dãy lệnh");
    OK(queue2->Signal(gate, 1));
    OK(queue2->Wait(step, count));
    OK(queue2->Signal(fence, ++mark));
    wait(mark);
    bool same = step->GetCompletedValue() == count;
    for (UINT i = 0; i < count; i++) same &= word(dst, i) == values[i];
    check(same, "đủ 97 bản chép sau khi huỷ list, fence chéo hai chiều");
    OK(al->Reset());
    D3D12_COMMAND_QUEUE_DESC desc = {};
    ID3D12CommandQueue *temp = NULL;
    if (!OK(dev->CreateCommandQueue(&desc, ID(ID3D12CommandQueue, &temp)))) return 1;
    OK(temp->Wait(gate, 2));
    OK(temp->Signal(step, count + 1));
    temp->Release();
    OK(gate->Signal(2));
    OK(queue->Signal(fence, ++mark));
    wait(mark);
    check(step->GetCompletedValue() == count && SUCCEEDED(dev->GetDeviceRemovedReason()),
          "huỷ hàng đang chờ bỏ tín hiệu treo, hàng khác còn chạy");
    gate->Release(); step->Release(); src->Release(); dst->Release();
    al->Release(); queue2->Release(); queue->Release(); fence->Release(); CloseHandle(event);
    return bad != 0;
}
int main(int argc, char **argv) {
    SetConsoleOutputCP(CP_UTF8); if (!OK(D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, ID(ID3D12Device, &dev)))) return 1; D3D12_COMMAND_QUEUE_DESC qd = {}; OK(dev->CreateCommandQueue(&qd, ID(ID3D12CommandQueue, &queue))); qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE; OK(dev->CreateCommandQueue(&qd, ID(ID3D12CommandQueue, &queue2))); OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, ID(ID3D12CommandAllocator, &al))); OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al, NULL, ID(ID3D12GraphicsCommandList, &list))); OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &fence))); event = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (argc > 1 && !strcmp(argv[1], "dispatch")) return dispatch_test();
    views = heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, true); samps = heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 8, true); rtvs = heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 8, false); dsvs = heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 2, false); cpu = heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, false); vstep = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); rstep = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); vc = views->GetCPUDescriptorHandleForHeapStart(); vg = views->GetGPUDescriptorHandleForHeapStart(); rc = rtvs->GetCPUDescriptorHandleForHeapStart(); dc = dsvs->GetCPUDescriptorHandleForHeapStart(); cc = cpu->GetCPUDescriptorHandleForHeapStart();
    rt = make(texdesc(W_, W_, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RENDER_TARGET); back = readback(2 * PITCH * W_); dev->CreateRenderTargetView(rt, NULL, rat(0));
    static const Vert v[] = { // 0: nửa trên trái, xanh lá, z 0.5, thuận kim. 3: nửa dưới phải, đỏ 0.2. 6: nửa dưới phải ngược kim. 9: nửa dưới phải z 0.7. 12: nửa dưới phải tím. 15: phủ kín, màu là uv
        { { -1, 1, 0.5f, 1 }, { 0, 1, 0, 1 } }, { { 1, 1, 0.5f, 1 }, { 0, 1, 0, 1 } }, { { -1, -1, 0.5f, 1 }, { 0, 1, 0, 1 } },
        { { 1, 1, 0.5f, 1 }, { 0.2f, 0, 0, 1 } }, { { 1, -1, 0.5f, 1 }, { 0.2f, 0, 0, 1 } }, { { -1, -1, 0.5f, 1 }, { 0.2f, 0, 0, 1 } }, { { 1, 1, 0.5f, 1 }, { 1, 0, 0, 1 } }, { { -1, -1, 0.5f, 1 }, { 1, 0, 0, 1 } }, { { 1, -1, 0.5f, 1 }, { 1, 0, 0, 1 } },
        { { 1, 1, 0.7f, 1 }, { 1, 0, 0, 1 } }, { { 1, -1, 0.7f, 1 }, { 1, 0, 0, 1 } }, { { -1, -1, 0.7f, 1 }, { 1, 0, 0, 1 } }, { { 1, 1, 0.5f, 1 }, { 1, 0, 1, 1 } }, { { 1, -1, 0.5f, 1 }, { 1, 0, 1, 1 } }, { { -1, -1, 0.5f, 1 }, { 1, 0, 1, 1 } },
        { { -1, 1, 0.5f, 1 }, { 0, 0, 0, 1 } }, { { 1, 1, 0.5f, 1 }, { 1, 0, 0, 1 } }, { { -1, -1, 0.5f, 1 }, { 0, 1, 0, 1 } }, { { 1, 1, 0.5f, 1 }, { 1, 0, 0, 1 } }, { { 1, -1, 0.5f, 1 }, { 1, 1, 0, 1 } }, { { -1, -1, 0.5f, 1 }, { 0, 1, 0, 1 } } };
    vb = upload(v, sizeof(v)); vbv = { vb->GetGPUVirtualAddress(), sizeof(v), sizeof(Vert) };
    if (argc > 1 && !strcmp(argv[1], "tachcanh")) return scene_test12(false);
    if (argc > 1 && !strcmp(argv[1], "tachcanh.cs")) return scene_test12(true);
    if (argc > 1 && !strcmp(argv[1], "tachcanh.uv")) return scene_test12(false,true);
    if (argc > 1 && !strcmp(argv[1], "nap")) { t_load_burst(); return bad != 0; }
    if (argc > 1 && !strcmp(argv[1], "bc.file")) { t_bc_file(); return bad != 0; }
    if (argc > 1 && !strcmp(argv[1], "gpu.bytes")) { gpu_bytes(); return bad != 0; }
    if (argc > 1 && !strcmp(argv[1], "do")) { t_bench(); return bad; }
    t_device(); t_root(); t_draw(); t_bind(); t_compute(); t_copy(); t_sync(); t_reuse(); t_burst(); Sleep(4500); t_draw(); /* mem.shaderxong: module đã trả thì pipeline dựng lại vẫn phải vẽ đúng */ t_near(); t_more(); t_new(); t_hlsl(); if (compile) { t_stage(); t_lean(); } t_bc();
    printf("%s: %d đạt, %d sai\n", bad ? "SAI" : "đạt", good, bad); fflush(stdout); return bad ? 1 : 0;
}
