#include <windows.h>
#include <d3d11.h>
#include <stdio.h>
#include "d3d_dxbc.h"

static ID3D11Device *dev;
static ID3D11DeviceContext *ctx;
static ID3D11PixelShader *flat, *sampled, *increment;
static ID3D11Buffer *cb;
static int bad;
static const UINT edge = 64;
static UINT expected[edge * edge];

static void fail(const char *where, HRESULT hr) {
    printf("SAI %s: %08lx\nsai: %d\n", where, (unsigned long)hr, bad + 1);
    fflush(stdout);
    ExitProcess(bad + 1);
}
#define OK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) fail(#call, hr_); } while (0)

static ID3D11VertexShader *vertex() {
    Code c;
    op(c, 106 | 1 << 11, {});
    op(c, 96, {dst(VREG, 0, X)}, {6});
    op(c, 103, {dst(OUTPUT, 0, XYZW)}, {1});
    op(c, 101, {dst(OUTPUT, 1, XY)});
    op(c, 104, {}, {1});
    op(c, AND, {dst(TEMP, 0, X), srcr(VREG, 0, 0), immu(1,1,1,1)});
    op(c, 85, {dst(TEMP, 0, Y), srcr(VREG, 0, 0), immu(1,1,1,1)});
    op(c, UTOF, {dst(TEMP, 0, XY), srcr(TEMP, 0, ALL)});
    op(c, MOV, {dst(OUTPUT, 1, XY), srcr(TEMP, 0, ALL)});
    op(c, MAD, {dst(OUTPUT, 0, XY), srcr(TEMP, 0, ALL), imm(2,-2,0,0), imm(-1,1,0,0)});
    op(c, MOV, {dst(OUTPUT, 0, Z | W), imm(0,0,0,1)});
    op(c, RET, {});
    auto b = dxbc(1, {{"SV_VertexID",0,6,1,0,X,X}},
                  {{"SV_Position",0,1,3,0,XYZW,0},{"TEXCOORD",0,0,3,1,XY,0}}, c);
    ID3D11VertexShader *vs;
    OK(dev->CreateVertexShader(b.data(), b.size(), NULL, &vs));
    return vs;
}

static ID3D11PixelShader *pixel(bool texture, bool add) {
    Code c;
    op(c, 106 | 1 << 11, {});
    if (texture) {
        op(c, 90, {samp(0)});
        op(c, 88 | 3 << 11, {Op{{RESOURCE << 12 | 1u << 20, 0}, 2}}, {0x5555});
        op(c, 98 | 2 << 11, {dst(VREG, 1, XY)});
    } else op(c, 89, {cbuf(0, 1, ALL)});
    op(c, 101, {dst(OUTPUT, 0, XYZW)});
    if (texture) {
        op(c, 104, {}, {1});
        op(c, SAMPLE, {dst(TEMP, 0, XYZW), srcr(VREG, 1, swz(0,1,0,1)), srcr(RESOURCE, 0, ALL), samp(0)});
        op(c, ADD, {dst(OUTPUT, 0, XYZW), srcr(TEMP, 0, ALL), imm(add ? 1.f : 0.f,0,0,0)});
    } else op(c, MOV, {dst(OUTPUT, 0, XYZW), cbuf(0, 0, ALL)});
    op(c, RET, {});
    auto b = dxbc(0, {{"SV_Position",0,1,3,0,XYZW,0},{"TEXCOORD",0,0,3,1,XY,(BYTE)(texture ? XY : 0)}},
                  {{"SV_Target",0,0,3,0,XYZW,0}}, c);
    ID3D11PixelShader *ps;
    OK(dev->CreatePixelShader(b.data(), b.size(), NULL, &ps));
    return ps;
}

struct Image {
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    Image(UINT size, DXGI_FORMAT format, UINT flags, const void *data = NULL) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = d.Height = size;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = format;
        d.BindFlags = flags;
        if (!flags) {
            d.Usage = D3D11_USAGE_STAGING;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        }
        D3D11_SUBRESOURCE_DATA init = {data, size * 4, 0};
        OK(dev->CreateTexture2D(&d, data ? &init : NULL, &tex));
        if (flags & D3D11_BIND_SHADER_RESOURCE) OK(dev->CreateShaderResourceView(tex, NULL, &srv));
        if (flags & D3D11_BIND_RENDER_TARGET) OK(dev->CreateRenderTargetView(tex, NULL, &rtv));
    }
    ~Image() {
        if (srv) srv->Release();
        if (rtv) rtv->Release();
        tex->Release();
    }
};

static void check(const char *name, Image &target, Image &stage) {
    ctx->OMSetRenderTargets(0, NULL, NULL);
    ctx->CopyResource(stage.tex, target.tex);
    D3D11_MAPPED_SUBRESOURCE m;
    OK(ctx->Map(stage.tex, 0, D3D11_MAP_READ, 0, &m));
    for (UINT y = 0; y < edge; ++y) {
        const UINT *row = (const UINT *)((BYTE *)m.pData + y * m.RowPitch);
        for (UINT x = 0; x < edge; ++x) {
            UINT want = expected[y * edge + x];
            if (row[x] != want && bad++ < 6)
                printf("SAI %s (%u,%u): %08x != %08x\n", name, x, y, row[x], want);
        }
    }
    ctx->Unmap(stage.tex, 0);
}

static void draw(UINT i, ID3D11ShaderResourceView *src = NULL, UINT size = 1) {
    D3D11_VIEWPORT vp = {(float)(i % edge), (float)(i / edge), (float)size, (float)size, 0, 1};
    ctx->RSSetViewports(1, &vp);
    if (src) ctx->PSSetShaderResources(0, 1, &src);
    ctx->Draw(4, 0);
    if (src) {
        src = NULL;
        ctx->PSSetShaderResources(0, 1, &src);
    }
}

static void alternate() {
    // R32_FLOAT giữ chính xác từng lần cộng, kể cả sau 255 lượt.
    float seed[edge * edge];
    for (UINT i = 0; i < edge * edge; ++i) seed[i] = (float)i;
    UINT flags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    Image a(edge, DXGI_FORMAT_R32_FLOAT, flags, seed), b(edge, DXGI_FORMAT_R32_FLOAT, flags);
    Image stage(edge, DXGI_FORMAT_R32_FLOAT, 0);
    ctx->PSSetShader(increment, NULL, 0);
    for (UINT i = 0; i < 600; ++i) {
        ctx->OMSetRenderTargets(1, (i & 1) ? &a.rtv : &b.rtv, NULL);
        draw(0, (i & 1) ? b.srv : a.srv, edge);
    }
    ctx->Flush();
    for (UINT i = 0; i < edge * edge; ++i) expected[i] = bits(seed[i] + 600);
    check("600", a, stage);
    for (UINT i = 0; i < edge * edge; ++i) expected[i] = bits(seed[i] + 599);
    check("599", b, stage);
}

static void begin_frame(Image &target, ID3D11PixelShader *ps) {
    const float zero[4] = {};
    memset(expected, 0, sizeof expected);
    ctx->OMSetRenderTargets(1, &target.rtv, NULL);
    ctx->ClearRenderTargetView(target.rtv, zero);
    ctx->PSSetShader(ps, NULL, 0);
}

static UINT color(UINT i) { return 0xff000000u | ((i + 1) * 2654435761u); }

static DWORD WINAPI watchdog(void *done) {
    if (WaitForSingleObject((HANDLE)done, 5000) != WAIT_OBJECT_0)
        fail("GetData > 5s", HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    return 0;
}

static void queries(Image &target, Image &stage) {
    const UINT count = 500;
    ID3D11Query *q[2 * count], *clockQuery;
    D3D11_QUERY_DESC desc = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
    OK(dev->CreateQuery(&desc, &clockQuery));
    for (UINT i = 0; i < 2 * count; ++i) {
        desc.Query = (i & 1) ? D3D11_QUERY_TIMESTAMP : D3D11_QUERY_OCCLUSION;
        OK(dev->CreateQuery(&desc, &q[i]));
    }
    begin_frame(target, flat);
    ctx->Begin(clockQuery);
    for (UINT i = 0; i < count; ++i) {
        ctx->Begin(q[2*i]);
        draw(i);
        ctx->End(q[2*i]);
        ctx->End(q[2*i+1]);
        expected[i] = color(1999);
    }
    ctx->End(clockQuery);
    HANDLE done = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!done) fail("CreateEvent", E_FAIL);
    HANDLE thread = CreateThread(NULL, 0, watchdog, done, 0, NULL);
    if (!thread) fail("CreateThread", E_FAIL);
    DWORD start = GetTickCount();
    UINT64 values[2 * count] = {};
    for (UINT i = 0; i < 2 * count; ++i)
        OK(ctx->GetData(q[i], &values[i], 8, D3D11_ASYNC_GETDATA_DONOTFLUSH));
    auto read = [&](ID3D11Query *query, void *out, UINT size) {
        for (;;) {
            HRESULT hr = ctx->GetData(query, out, size, 0);
            OK(hr);
            if (GetTickCount() - start >= 5000) fail("GetData > 5s", E_FAIL);
            if (hr == S_OK) break;
            Sleep(0);
        }
    };
    for (UINT i = 0; i < 2 * count; ++i) read(q[i], &values[i], 8);
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT timing = {};
    read(clockQuery, &timing, sizeof timing);
    SetEvent(done);
    if (WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0) fail("watchdog", E_FAIL);
    CloseHandle(thread);
    CloseHandle(done);
    clockQuery->Release();
    if (!timing.Frequency || timing.Disjoint) { printf("SAI timestamp disjoint\n"); ++bad; }
    for (UINT i = 0; i < 2 * count; ++i) {
        bool wrong = (i & 1) ? (!values[i] || (i > 1 && values[i] < values[i-2])) : values[i] != 1;
        if (wrong && bad++ < 6) printf("SAI query %u: %llu\n", i, (unsigned long long)values[i]);
        q[i]->Release();
    }
    check("query", target, stage);
}

static void frames() {
    const DXGI_FORMAT fmt = DXGI_FORMAT_R8G8B8A8_UNORM;
    Image target(edge, fmt, D3D11_BIND_RENDER_TARGET), stage(edge, fmt, 0);
    begin_frame(target, flat);
    ctx->PSSetConstantBuffers(0, 1, &cb);
    for (UINT i = 0; i < 2000; ++i) {
        UINT v = expected[i] = color(i);
        float rgba[] = {(v & 255)/255.f, ((v >> 8) & 255)/255.f, ((v >> 16) & 255)/255.f, 1};
        D3D11_MAPPED_SUBRESOURCE m;
        OK(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m));
        memcpy(m.pData, rgba, sizeof rgba);
        ctx->Unmap(cb, 0);
        draw(i);
    }
    check("discard", target, stage);
    for (UINT f = 0; f < 5; ++f) {
        begin_frame(target, sampled);
        for (UINT i = 0; i < 300; ++i) {
            expected[i] = color(f * 300 + i);
            Image src(1, fmt, D3D11_BIND_SHADER_RESOURCE, &expected[i]);
            draw(i, src.srv);
        }
        check("release", target, stage);
    }
    queries(target, stage);
    begin_frame(target, sampled);
    Image src(1, fmt, D3D11_BIND_SHADER_RESOURCE);
    for (UINT i = 0; i < 200; ++i) {
        expected[i] = color(i);
        ctx->UpdateSubresource(src.tex, 0, NULL, &expected[i], 4, 0);
        draw(i, src.srv);
    }
    check("update", target, stage);
}

int main() {
    HMODULE lib = LoadLibraryA("d3d11.dll");
    auto create = reinterpret_cast<decltype(&D3D11CreateDevice)>(lib ? (void *)GetProcAddress(lib, "D3D11CreateDevice") : nullptr);
    if (!create) fail("D3D11CreateDevice", E_FAIL);
    OK(create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &dev, NULL, &ctx));
    ID3D11VertexShader *vs = vertex();
    flat = pixel(false, false);
    sampled = pixel(true, false);
    increment = pixel(true, true);
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = 16;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    OK(dev->CreateBuffer(&bd, NULL, &cb));
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxAnisotropy = 1;
    ID3D11SamplerState *sampler;
    OK(dev->CreateSamplerState(&sd, &sampler));
    ctx->PSSetSamplers(0, 1, &sampler);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->VSSetShader(vs, NULL, 0);
    alternate();
    frames();
    ctx->ClearState();
    sampler->Release();
    cb->Release();
    increment->Release();
    sampled->Release();
    flat->Release();
    vs->Release();
    ctx->Release();
    dev->Release();
    printf("sai: %d\n", bad);
    return bad;
}
