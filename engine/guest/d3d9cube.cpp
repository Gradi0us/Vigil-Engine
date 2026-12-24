// Direct3D 9 qua DXVK: khối lập phương bằng ống dựng hình cố định (không shader), đèn, texture, chiều sâu, rồi đọc ngược.
// d3d9cube.exe [số khung]. Cần d3d9.dll của DXVK đặt cạnh EXE.
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(const char *what, HRESULT r) { printf("SAI %s: %08lx\n", what, (unsigned long)r); fflush(stdout); ExitProcess(1); }
#define OK(x) do { HRESULT r_ = (x); if (FAILED(r_)) fail(#x, r_); } while (0)
static bool quit; static int bad;
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DESTROY) { quit = true; PostQuitMessage(0); return 0; } return DefWindowProcA(w, m, a, b); }
struct Vert { float x, y, z, nx, ny, nz, u, v; };
enum { FVF = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1 };
static D3DMATRIX mul(const D3DMATRIX &a, const D3DMATRIX &b) { D3DMATRIX o; for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) { float v = 0; for (int k = 0; k < 4; k++) v += a.m[r][k] * b.m[k][c]; o.m[r][c] = v; } return o; }

int main(int argc, char **argv) {
    int limit = argc > 1 ? atoi(argv[1]) : 0;
    WNDCLASSA wc = {}; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "d3d9cube"; wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW); RegisterClassA(&wc);
    RECT rc = { 0, 0, 640, 480 }; AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, 0);
    HWND win = CreateWindowA("d3d9cube", "Direct3D 9 trong Vigil", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 40, rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, wc.hInstance, NULL);
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION); if (!d3d) fail("Direct3DCreate9", 0);
    D3DADAPTER_IDENTIFIER9 id; OK(d3d->GetAdapterIdentifier(0, 0, &id)); D3DDISPLAYMODE dm; OK(d3d->GetAdapterDisplayMode(0, &dm));
    printf("GPU: %s, màn hình %ux%u\n", id.Description, dm.Width, dm.Height); fflush(stdout);
    D3DPRESENT_PARAMETERS pp = {}; pp.BackBufferWidth = 640; pp.BackBufferHeight = 480; pp.BackBufferFormat = D3DFMT_X8R8G8B8; pp.BackBufferCount = 1; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = win; pp.Windowed = TRUE; pp.EnableAutoDepthStencil = TRUE; pp.AutoDepthStencilFormat = D3DFMT_D24S8; pp.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
    IDirect3DDevice9 *dev; OK(d3d->CreateDevice(0, D3DDEVTYPE_HAL, win, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev));

    Vert vert[36], *o = vert;
    for (int f = 0; f < 6; f++) for (int k = 0; k < 6; k++, o++) {
        static const int tri[6] = { 0, 1, 2, 1, 3, 2 }; int ax = f / 2, p = (ax + 1) % 3, q = (ax + 2) % 3, c = tri[k]; float s = f & 1 ? 1.f : -1.f, at[3], n[3] = { 0, 0, 0 };
        at[ax] = s; at[p] = c & 1 ? 1.f : -1.f; at[q] = c & 2 ? 1.f : -1.f; n[ax] = s; *o = { at[0], at[1], at[2], n[0], n[1], n[2], (float)(c & 1), (float)(c >> 1) };
    }
    IDirect3DVertexBuffer9 *vb; void *m; OK(dev->CreateVertexBuffer(sizeof(vert), D3DUSAGE_WRITEONLY, FVF, D3DPOOL_MANAGED, &vb, NULL)); OK(vb->Lock(0, 0, &m, 0)); memcpy(m, vert, sizeof(vert)); vb->Unlock();
    IDirect3DTexture9 *tex; D3DLOCKED_RECT lr; OK(dev->CreateTexture(128, 128, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, NULL)); OK(tex->LockRect(0, &lr, NULL, 0));
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) { bool on = (x / 16 + y / 16) & 1; int edge = x < 3 || y < 3 || x > 124 || y > 124; ((DWORD *)((BYTE *)lr.pBits + y * lr.Pitch))[x] = edge ? 0xffffffff : on ? 0xffe0b040 : 0xff405a80; }
    tex->UnlockRect(0);

    LARGE_INTEGER t0, t1, hz; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t0);
    int frame = 0;
    while (!quit && (!limit || frame < limit)) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        OK(dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff2a1a33, 1, 0)); OK(dev->BeginScene());
        dev->SetStreamSource(0, vb, 0, sizeof(Vert)); dev->SetFVF(FVF); dev->SetTexture(0, tex); dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR); dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR); dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE); dev->SetRenderState(D3DRS_LIGHTING, TRUE); dev->SetRenderState(D3DRS_AMBIENT, 0xff404040);
        D3DLIGHT9 l = {}; l.Type = D3DLIGHT_DIRECTIONAL; l.Diffuse = { 0.9f, 0.9f, 0.9f, 1 }; l.Direction = { -0.4f, -0.7f, 0.6f }; dev->SetLight(0, &l); dev->LightEnable(0, TRUE); D3DMATERIAL9 mt = {}; mt.Diffuse = mt.Ambient = { 1, 1, 1, 1 }; dev->SetMaterial(&mt);
        D3DMATRIX pj = { { { 1.5f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 100 / 99.f, 1, 0, 0, -100 / 99.f, 0 } } }; dev->SetTransform(D3DTS_PROJECTION, &pj);
        for (int k = 0; k < 2; k++) {
            float a = (float)frame * 0.03f + 0.6f, b = k ? -0.5f : 0.5f + (float)frame * 0.011f, ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
            D3DMATRIX y = { { { ca, 0, -sa, 0, 0, 1, 0, 0, sa, 0, ca, 0, 0, 0, 0, 1 } } }, x = { { { 1, 0, 0, 0, 0, cb, sb, 0, 0, -sb, cb, 0, k ? 1.1f : -0.6f, k ? -0.5f : 0.1f, k ? 6.2f : 5.0f, 1 } } }, w = mul(y, x);
            dev->SetTransform(D3DTS_WORLD, &w); OK(dev->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 12));
        }
        OK(dev->EndScene());
        if (!frame) {
            IDirect3DSurface9 *bb, *sys; OK(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)); OK(dev->CreateOffscreenPlainSurface(640, 480, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL)); OK(dev->GetRenderTargetData(bb, sys)); OK(sys->LockRect(&lr, NULL, D3DLOCK_READONLY));
            DWORD bg = ((DWORD *)lr.pBits)[3] & 0xffffff, mid = ((DWORD *)((BYTE *)lr.pBits + 240 * lr.Pitch))[240] & 0xffffff; bool ok = bg == 0x2a1a33 && mid != bg; if (!ok) bad++;
            printf("%s đọc ngược: nền %06lx, giữa %06lx\n", ok ? "đạt" : "SAI", (unsigned long)bg, (unsigned long)mid); sys->UnlockRect(); sys->Release(); bb->Release();
        }
        OK(dev->Present(NULL, NULL, NULL, NULL)); frame++;
    }
    QueryPerformanceCounter(&t1);
    tex->Release(); vb->Release(); ULONG left = dev->Release(); d3d->Release();
    printf("%s: %d khung, %.1f khung mỗi giây, device còn %lu lượt giữ\n", bad ? "SAI" : "đạt", frame, frame / ((double)(t1.QuadPart - t0.QuadPart) / (double)hz.QuadPart), (unsigned long)left); fflush(stdout);
    return bad ? 1 : 0;
}
