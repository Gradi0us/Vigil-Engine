// Direct3D 11 qua DXVK nguyên bản: thử xóa, chép, đọc ngược, compute, rồi vẽ khối lập phương có texture, chiều sâu, ánh sáng.
// d3d11cube.exe [số khung] [--full]: --full chuyển sang toàn màn hình ở khung 5 rồi trở lại ở khung 15. Tự kiểm màu, in SAI nếu lệch, mã thoát 1. Cần d3d11.dll và dxgi.dll của DXVK đặt cạnh EXE.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "d3d_dxbc.h"

static std::vector<BYTE> fill_cs() { // u0[id.xy] = ((id.x ^ id.y) & 1, id.x, id.y, 1) / 8
    Code c;
    op(c, 106 | 1 << 11, {});
    op(c, 156 | 3 << 11, { Op{ { UAV << 12 | 1u << 20, 0 }, 2 } }, { 0x5555 });  // dcl_uav_typed_texture2d (float x4) u0
    op(c, 95, { Op{ { 2 | XY << 4 | THREAD_ID << 12 }, 1 } }); op(c, 104, {}, { 1 });
    op(c, 155, {}, { 4, 4, 1 });                                                 // dcl_thread_group 4, 4, 1
    op(c, XOR, { dst(TEMP, 0, X), tid(swz(0, 0, 0, 0)), tid(swz(1, 1, 1, 1)) });
    op(c, AND, { dst(TEMP, 0, X), srcr(TEMP, 0, 0), immu(1, 1, 1, 1) });
    op(c, MOV, { dst(TEMP, 0, Y | Z), tid(swz(0, 0, 1, 1)) });
    op(c, UTOF, { dst(TEMP, 0, XYZ), srcr(TEMP, 0, ALL) });
    op(c, MUL, { dst(TEMP, 0, XYZ), srcr(TEMP, 0, ALL), imm(1, 0.125f, 0.125f, 0) });
    op(c, MOV, { dst(TEMP, 0, W), imm(1, 1, 1, 1) });
    op(c, STORE_UAV_TYPED, { dst(UAV, 0, XYZW), tid(swz(0, 1, 1, 1)), srcr(TEMP, 0, ALL) });
    op(c, RET, {});
    return dxbc(5, {}, {}, c);
}

// ==== chương trình ====
static int bad;
static void fail(const char *what, HRESULT r) { printf("SAI %s: %08lx\n", what, (unsigned long)r); fflush(stdout); ExitProcess(1); }
#define OK(x) do { HRESULT r_ = (x); if (FAILED(r_)) fail(#x, r_); } while (0)
static ID3D11Device *dev; static ID3D11DeviceContext *ctx;

static UINT pixel(ID3D11Texture2D *t, UINT x, UINT y) { // đọc ngược một điểm RGBA8
    D3D11_TEXTURE2D_DESC d; t->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
    ID3D11Texture2D *s; OK(dev->CreateTexture2D(&d, NULL, &s));
    ctx->CopyResource(s, t);
    D3D11_MAPPED_SUBRESOURCE m; OK(ctx->Map(s, 0, D3D11_MAP_READ, 0, &m));
    UINT v = *(UINT *)((BYTE *)m.pData + y * m.RowPitch + x * 4);
    ctx->Unmap(s, 0); s->Release();
    return v;
}
static void want(const char *what, UINT got, UINT must, int slack = 1) {
    bool ok = true;
    for (int k = 0; k < 32; k += 8) if (abs((int)(got >> k & 255) - (int)(must >> k & 255)) > slack) ok = false;
    printf("%s %s: %08x%s", ok ? "đạt" : "SAI", what, got, ok ? "\n" : ""); if (!ok) { printf(", phải là %08x\n", must); bad++; }
    fflush(stdout);
}
static ID3D11Texture2D *texture(UINT w, UINT h, UINT bind, const void *data = NULL, DXGI_FORMAT f = DXGI_FORMAT_R8G8B8A8_UNORM) {
    D3D11_TEXTURE2D_DESC d = {}; d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = 1; d.Format = f; d.SampleDesc.Count = 1; d.BindFlags = bind;
    D3D11_SUBRESOURCE_DATA s = { data, w * 4, 0 }; ID3D11Texture2D *t;
    OK(dev->CreateTexture2D(&d, data ? &s : NULL, &t));
    return t;
}
static ID3D11Buffer *buffer(UINT size, UINT bind, const void *data, bool dynamic = false) {
    D3D11_BUFFER_DESC d = {}; d.ByteWidth = size; d.BindFlags = bind; if (dynamic) { d.Usage = D3D11_USAGE_DYNAMIC; d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; }
    D3D11_SUBRESOURCE_DATA s = { data, 0, 0 }; ID3D11Buffer *b; OK(dev->CreateBuffer(&d, data ? &s : NULL, &b)); return b;
}

struct Mat { float m[16]; };
static Mat mul(const Mat &a, const Mat &b) { Mat o; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float v = 0; for (int k = 0; k < 4; k++) v += a.m[k * 4 + r] * b.m[c * 4 + k]; o.m[c * 4 + r] = v; } return o; }
static Mat turn(float a, float b) { float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b); return mul(Mat{ { 1, 0, 0, 0, 0, cb, sb, 0, 0, -sb, cb, 0, 0, 0, 0, 1 } }, Mat{ { ca, 0, -sa, 0, 0, 1, 0, 0, sa, 0, ca, 0, 0, 0, 0, 1 } }); }

static bool quit;
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DESTROY) { quit = true; PostQuitMessage(0); return 0; } return DefWindowProcA(w, m, a, b); }

int main(int argc, char **argv) {
    int limit = 0; bool full = false; for (int k = 1; k < argc; k++) { if (!strcmp(argv[k], "--full")) full = true; else limit = atoi(argv[k]); }
    WNDCLASSA wc = {}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "d3d11cube"; wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    RegisterClassA(&wc);
    RECT rc = { 0, 0, 640, 480 }; AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, 0);
    HWND win = CreateWindowA("d3d11cube", "Direct3D 11 trong Vigil", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 40, rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, wc.hInstance, NULL);
    if (!win) fail("CreateWindow", (HRESULT)GetLastError());
    DXGI_SWAP_CHAIN_DESC sd = {}; sd.BufferCount = 2; sd.BufferDesc.Width = 640; sd.BufferDesc.Height = 480; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = win; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain *chain; D3D_FEATURE_LEVEL level;
    OK(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &sd, &chain, &dev, &level, &ctx));
    IDXGIDevice *gd; IDXGIAdapter *ad; DXGI_ADAPTER_DESC desc; OK(dev->QueryInterface(__uuidof(IDXGIDevice), (void **)&gd)); OK(gd->GetAdapter(&ad)); OK(ad->GetDesc(&desc));
    printf("GPU: %ls, mức %x.%x\n", desc.Description, level >> 12, level >> 8 & 15); fflush(stdout);

    // 1. xóa, ghi thẳng, chép một phần, đọc ngược
    ID3D11Texture2D *a = texture(64, 64, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE), *b = texture(64, 64, D3D11_BIND_SHADER_RESOURCE);
    ID3D11RenderTargetView *av; OK(dev->CreateRenderTargetView(a, NULL, &av));
    const float col[4] = { 0.25f, 0.5f, 0.75f, 1 }; ctx->ClearRenderTargetView(av, col);
    want("ClearRenderTargetView", pixel(a, 10, 20), 0xffbf8040);
    UINT small[16]; for (int k = 0; k < 16; k++) small[k] = 0xff000000u | (UINT)k * 0x0a0b0cu;
    D3D11_BOX box = { 8, 8, 0, 12, 12, 1 }; ctx->UpdateSubresource(a, 0, &box, small, 16, 0);
    want("UpdateSubresource", pixel(a, 9, 10), small[9], 0);
    ctx->CopySubresourceRegion(b, 0, 30, 30, 0, a, 0, &box);
    want("CopySubresourceRegion", pixel(b, 33, 33), small[15], 0);

    // 2. compute
    ID3D11Texture2D *u = texture(8, 8, D3D11_BIND_UNORDERED_ACCESS); ID3D11UnorderedAccessView *uv; OK(dev->CreateUnorderedAccessView(u, NULL, &uv));
    std::vector<BYTE> cs = fill_cs(), vs = cube_vs(), ps = cube_ps(); ID3D11ComputeShader *csh; OK(dev->CreateComputeShader(cs.data(), cs.size(), NULL, &csh));
    ctx->CSSetShader(csh, NULL, 0); ctx->CSSetUnorderedAccessViews(0, 1, &uv, NULL); ctx->Dispatch(2, 2, 1);
    ID3D11UnorderedAccessView *none = NULL; ctx->CSSetUnorderedAccessViews(0, 1, &none, NULL);
    want("compute shader", pixel(u, 6, 3), 0xff60bfff);

    // 3. khối lập phương
    ID3D11VertexShader *vsh; ID3D11PixelShader *psh; ID3D11InputLayout *il;
    OK(dev->CreateVertexShader(vs.data(), vs.size(), NULL, &vsh)); OK(dev->CreatePixelShader(ps.data(), ps.size(), NULL, &psh));
    const D3D11_INPUT_ELEMENT_DESC el[3] = { { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
    OK(dev->CreateInputLayout(el, 3, vs.data(), vs.size(), &il));
    float vert[24 * 8] = {}; WORD index[36]; float *o = vert;
    for (int f = 0; f < 6; f++) {
        int ax = f / 2, p = (ax + 1) % 3, q = (ax + 2) % 3; float s = f & 1 ? 1.f : -1.f;
        for (int k = 0; k < 4; k++, o += 8) { o[ax] = s; o[p] = k & 1 ? 1.f : -1.f; o[q] = k & 2 ? 1.f : -1.f; o[3 + ax] = s; o[6] = (float)(k & 1); o[7] = (float)(k >> 1); }
        static const WORD tri[2][6] = { { 0, 2, 1, 1, 2, 3 }, { 0, 1, 2, 1, 3, 2 } };
        for (int k = 0; k < 6; k++) index[f * 6 + k] = (WORD)(f * 4 + tri[f & 1][k]);
    }
    static UINT px[128 * 128]; // ô gạch: thấy ngay nếu uv, mip hay phối cảnh sai
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) { int row = y / 16, bx = (x + (row & 1) * 16) % 32; bool line = y % 16 < 2 || bx < 2; int n = (x * 7 + y * 13) % 17; px[y * 128 + x] = 0xff000000u | (line ? 0xc8c8c0u : (UINT)(0x30 + n) << 16 | (UINT)(0x50 + n) << 8 | (UINT)(0xb0 + n)); }
    D3D11_TEXTURE2D_DESC td = {}; td.Width = td.Height = 128; td.MipLevels = 0; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D *tex; ID3D11ShaderResourceView *srv; OK(dev->CreateTexture2D(&td, NULL, &tex)); ctx->UpdateSubresource(tex, 0, NULL, px, 512, 0); OK(dev->CreateShaderResourceView(tex, NULL, &srv)); ctx->GenerateMips(srv);
    D3D11_SAMPLER_DESC smd = {}; smd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; smd.MaxLOD = D3D11_FLOAT32_MAX; ID3D11SamplerState *sm; OK(dev->CreateSamplerState(&smd, &sm));
    ID3D11Buffer *vb = buffer(sizeof(vert), D3D11_BIND_VERTEX_BUFFER, vert), *ib = buffer(sizeof(index), D3D11_BIND_INDEX_BUFFER, index), *cb = buffer(128, D3D11_BIND_CONSTANT_BUFFER, NULL, true);
    ID3D11Texture2D *back, *zt; ID3D11RenderTargetView *rtv; ID3D11DepthStencilView *dsv; D3D11_TEXTURE2D_DESC bd;
    auto targets = [&] { OK(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&back)); back->GetDesc(&bd); zt = texture(bd.Width, bd.Height, D3D11_BIND_DEPTH_STENCIL, NULL, DXGI_FORMAT_D24_UNORM_S8_UINT); OK(dev->CreateRenderTargetView(back, NULL, &rtv)); OK(dev->CreateDepthStencilView(zt, NULL, &dsv)); };
    targets();
    ID3D11Query *seen; D3D11_QUERY_DESC qd = { D3D11_QUERY_OCCLUSION, 0 }; OK(dev->CreateQuery(&qd, &seen));

    LARGE_INTEGER t0, t1, hz; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t0);
    int frame = 0;
    while (!quit && (!limit || frame < limit)) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        if (full && (frame == 5 || frame == 15)) {
            ctx->ClearState(); rtv->Release(); dsv->Release(); back->Release(); zt->Release();
            HRESULT r = chain->SetFullscreenState(frame == 5, NULL); if (FAILED(r)) fail("SetFullscreenState", r);
            RECT cr; GetClientRect(win, &cr); OK(chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0)); targets(); BOOL on; chain->GetFullscreenState(&on, NULL);
            printf("%s %s: ảnh %ux%u, cửa sổ %ldx%ld\n", (on != 0) == (frame == 5) && (LONG)bd.Width == cr.right && (LONG)bd.Height == cr.bottom ? "đạt" : (bad++, "SAI"), on ? "toàn màn hình" : "về cửa sổ", bd.Width, bd.Height, cr.right, cr.bottom); fflush(stdout);
        }
        const float bg[4] = { 0.10f, 0.13f, 0.20f, 1 };
        ctx->OMSetRenderTargets(1, &rtv, dsv); ctx->ClearRenderTargetView(rtv, bg); ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
        D3D11_VIEWPORT vp = { 0, 0, (float)bd.Width, (float)bd.Height, 0, 1 }; ctx->RSSetViewports(1, &vp);
        UINT stride = 32, off = 0; ctx->IASetVertexBuffers(0, 1, &vb, &stride, &off); ctx->IASetIndexBuffer(ib, DXGI_FORMAT_R16_UINT, 0); ctx->IASetInputLayout(il); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vsh, NULL, 0); ctx->PSSetShader(psh, NULL, 0); ctx->VSSetConstantBuffers(0, 1, &cb); ctx->PSSetShaderResources(0, 1, &srv); ctx->PSSetSamplers(0, 1, &sm);
        if (!frame) ctx->Begin(seen);
        for (int k = 0; k < 2; k++) {
            struct { Mat mvp, t; } pc; pc.t = turn((float)frame * 0.03f + 0.6f, k ? -0.5f : 0.5f + (float)frame * 0.011f);
            Mat move = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, k ? 1.1f : -0.6f, k ? -0.5f : 0.1f, k ? 6.2f : 5.0f, 1 } }, pj = { { 1.5f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 100 / 99.f, 1, 0, 0, -100 / 99.f, 0 } };
            pc.mvp = mul(pj, mul(move, pc.t));
            D3D11_MAPPED_SUBRESOURCE m; OK(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)); memcpy(m.pData, &pc, sizeof(pc)); ctx->Unmap(cb, 0);
            ctx->DrawIndexed(36, 0, 0);
        }
        if (!frame) {
            ctx->End(seen); UINT64 n = 0; while (ctx->GetData(seen, &n, 8, 0) == S_FALSE) Sleep(1);
            printf("%s truy vấn che khuất: %u điểm\n", n > 20000 && n < 200000 ? "đạt" : (bad++, "SAI"), (unsigned)n);
            want("nền khung đầu", pixel(back, 3, 3), 0xff33211a);
            UINT mid = pixel(back, 240, 240); if (mid == 0xff33211a) { printf("SAI giữa khung không có khối nào\n"); bad++; }
        }
        HRESULT r = chain->Present(1, 0); if (FAILED(r)) fail("Present", r);
        frame++;
    }
    QueryPerformanceCounter(&t1);
    ctx->ClearState(); ctx->Flush();
    IUnknown *all[] = { seen, dsv, rtv, zt, back, cb, ib, vb, sm, srv, tex, il, psh, vsh, csh, uv, u, av, b, a, ad, gd, chain, ctx };
    for (IUnknown *k : all) k->Release();
    ULONG left = dev->Release();
    printf("%s: %d khung, %.1f khung mỗi giây, device còn %lu lượt giữ\n", bad ? "SAI" : "đạt", frame, frame / ((double)(t1.QuadPart - t0.QuadPart) / (double)hz.QuadPart), (unsigned long)left);
    fflush(stdout);
    return bad ? 1 : 0;
}
