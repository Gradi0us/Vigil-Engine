// Direct3D 11 nhiều luồng: 4 luồng cùng tạo tài nguyên và ghi deferred context, luồng chính chạy các danh sách lệnh, đổi cỡ swapchain giữa chừng.
// d3d11luong.exe [số vòng]: mỗi luồng tô ô của mình bằng một màu tính trước, đọc ngược để kiểm. In số lần sai.
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include <stdlib.h>
#include "d3d_dxbc.h"

static void fail(const char *what, HRESULT r) { printf("SAI %s: %08lx\n", what, (unsigned long)r); fflush(stdout); ExitProcess(1); }
#define OK(x) do { HRESULT r_ = (x); if (FAILED(r_)) fail(#x, r_); } while (0)
enum { THREADS = 4, DRAWS = 64, EDGE = 256 }; // mỗi luồng 64 ô 16 x 16 điểm
static ID3D11Device *dev; static ID3D11DeviceContext *ctx; static ID3D11RenderTargetView *rtv; static ID3D11VertexShader *vs; static ID3D11PixelShader *ps;
static HANDLE go[THREADS], ready[THREADS]; static ID3D11CommandList *lists[THREADS]; static volatile LONG round_no; static bool stop;
static UINT color_of(int t, int d, LONG r) { UINT v = (UINT)(t * 73 + d * 151 + r * 29) * 2654435761u; return v | 0xff000000u; }

static std::vector<BYTE> quad_vs() { // ô vuông: o0.xy = cb0[0].xy + (id & 1, id >> 1) * cb0[0].zw, dựng từ SV_VertexID bằng AND và USHR
    Code c; enum { USHR = 85 };
    op(c, 106 | 1 << 11, {}); op(c, 89, { cbuf(0, 2, ALL) }); op(c, 96, { dst(VREG, 0, X) }, { 6 }); op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 104, {}, { 1 });
    op(c, AND, { dst(TEMP, 0, X), srcr(VREG, 0, 0), immu(1, 1, 1, 1) }); op(c, USHR, { dst(TEMP, 0, Y), srcr(VREG, 0, 0), immu(1, 1, 1, 1) }); op(c, UTOF, { dst(TEMP, 0, XY), srcr(TEMP, 0, ALL) });
    op(c, MAD, { dst(OUTPUT, 0, XY), srcr(TEMP, 0, ALL), cbuf(0, 0, swz(2, 3, 2, 3)), cbuf(0, 0, ALL) }); op(c, MOV, { dst(OUTPUT, 0, Z | W), imm(0, 0, 0, 1) }); op(c, RET, {});
    return dxbc(1, { { "SV_VertexID", 0, 6, 1, 0, X, X } }, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 } }, c);
}
static std::vector<BYTE> flat_ps() { Code c; op(c, 106 | 1 << 11, {}); op(c, 89, { cbuf(0, 2, ALL) }); op(c, 101, { dst(OUTPUT, 0, XYZW) }); op(c, MOV, { dst(OUTPUT, 0, XYZW), cbuf(0, 1, ALL) }); op(c, RET, {}); return dxbc(0, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 } }, { { "SV_Target", 0, 0, 3, 0, XYZW, 0 } }, c); }

static DWORD WINAPI work(void *arg) {
    int t = (int)(INT_PTR)arg; ID3D11DeviceContext *dc; OK(dev->CreateDeferredContext(0, &dc));
    for (;;) {
        WaitForSingleObject(go[t], INFINITE); if (stop) break;
        LONG r = round_no; D3D11_VIEWPORT vp = { 0, 0, EDGE, EDGE, 0, 1 };
        dc->OMSetRenderTargets(1, &rtv, NULL); dc->RSSetViewports(1, &vp); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); dc->VSSetShader(vs, NULL, 0); dc->PSSetShader(ps, NULL, 0);
        for (int d = 0; d < DRAWS; d++) {
            UINT v = color_of(t, d, r); int cell = t * DRAWS + d, x = cell % 16, y = cell / 16;
            float k[8] = { -1 + x / 8.f, 1 - y / 8.f, 1 / 8.f, -1 / 8.f, (v & 255) / 255.f, (v >> 8 & 255) / 255.f, (v >> 16 & 255) / 255.f, 1 };
            D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = 32; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.Usage = D3D11_USAGE_IMMUTABLE; D3D11_SUBRESOURCE_DATA sd = { k, 0, 0 };
            ID3D11Buffer *cb; OK(dev->CreateBuffer(&bd, &sd, &cb)); dc->VSSetConstantBuffers(0, 1, &cb); dc->PSSetConstantBuffers(0, 1, &cb); dc->Draw(4, 0); cb->Release();
        }
        OK(dc->FinishCommandList(FALSE, &lists[t])); SetEvent(ready[t]);
    }
    dc->Release(); return 0;
}
int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 20, bad = 0;
    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "d3d11luong"; RegisterClassA(&wc);
    HWND win = CreateWindowA("d3d11luong", "D3D11 nhiều luồng", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 400, 300, NULL, NULL, wc.hInstance, NULL);
    DXGI_SWAP_CHAIN_DESC sd = {}; sd.BufferCount = 2; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = win; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain *chain; OK(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &sd, &chain, &dev, NULL, &ctx));
    std::vector<BYTE> v = quad_vs(), p = flat_ps(); OK(dev->CreateVertexShader(v.data(), v.size(), NULL, &vs)); OK(dev->CreatePixelShader(p.data(), p.size(), NULL, &ps));
    D3D11_TEXTURE2D_DESC td = {}; td.Width = td.Height = EDGE; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_RENDER_TARGET; ID3D11Texture2D *t, *s; OK(dev->CreateTexture2D(&td, NULL, &t)); OK(dev->CreateRenderTargetView(t, NULL, &rtv));
    td.BindFlags = 0; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; OK(dev->CreateTexture2D(&td, NULL, &s));
    HANDLE th[THREADS]; for (int k = 0; k < THREADS; k++) { go[k] = CreateEventA(NULL, FALSE, FALSE, NULL); ready[k] = CreateEventA(NULL, FALSE, FALSE, NULL); th[k] = CreateThread(NULL, 0, work, (void *)(INT_PTR)k, 0, NULL); }
    DWORD t0 = GetTickCount(); const float none[4] = { 0, 0, 0, 0 };
    for (int r = 0; r < rounds; r++) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        round_no = r; ctx->ClearRenderTargetView(rtv, none); for (int k = 0; k < THREADS; k++) SetEvent(go[k]);
        for (int k = 0; k < THREADS; k++) { WaitForSingleObject(ready[k], INFINITE); ctx->ExecuteCommandList(lists[k], FALSE); lists[k]->Release(); }
        ctx->CopyResource(s, t); D3D11_MAPPED_SUBRESOURCE m; OK(ctx->Map(s, 0, D3D11_MAP_READ, 0, &m));
        for (int c = 0; c < THREADS * DRAWS; c++) { UINT got = *(UINT *)((BYTE *)m.pData + (c / 16 * 16 + 8) * m.RowPitch + (c % 16 * 16 + 8) * 4), must = color_of(c / DRAWS, c % DRAWS, r); if (got != must && bad++ < 5) printf("SAI vòng %d ô %d: %08x, phải là %08x\n", r, c, got, must); }
        ctx->Unmap(s, 0);
        if (r % 5 == 4) { SetWindowPos(win, NULL, 0, 0, 400 + r % 40 * 8, 300 + r % 40 * 6, SWP_NOMOVE | SWP_NOZORDER); ctx->ClearState(); OK(chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0)); }
        ID3D11Texture2D *bb; D3D11_TEXTURE2D_DESC bd; OK(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb)); bb->GetDesc(&bd); D3D11_BOX box = { 0, 0, 0, bd.Width < EDGE ? bd.Width : EDGE, bd.Height < EDGE ? bd.Height : EDGE, 1 };
        RECT cr; GetClientRect(win, &cr); if (r % 5 == 4 && ((UINT)cr.right != bd.Width || (UINT)cr.bottom != bd.Height)) { printf("SAI cỡ sau ResizeBuffers: %ux%u, cửa sổ %ldx%ld\n", bd.Width, bd.Height, cr.right, cr.bottom); bad++; }
        ctx->CopySubresourceRegion(bb, 0, 0, 0, 0, t, 0, &box); bb->Release(); OK(chain->Present(0, 0));
    }
    stop = true; for (int k = 0; k < THREADS; k++) SetEvent(go[k]); WaitForMultipleObjects(THREADS, th, TRUE, INFINITE);
    printf("%s: %d vòng, %d luồng, %d lần vẽ, %d ô sai, %lu ms\n", bad ? "SAI" : "đạt", rounds, THREADS, rounds * THREADS * DRAWS, bad, GetTickCount() - t0); fflush(stdout);
    return bad ? 1 : 0; // thoát khi device còn sống, để thử DLL đóng lúc luồng của DXVK đang chạy
}
