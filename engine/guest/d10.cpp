// thử nhanh lớp D3D10
#include <windows.h>
#include <d3d10_1.h>
#include <d3d10effect.h>
#include <d3d10shader.h>
#include <stdio.h>
#include "d3d_dxbc.h"
static int bad, good; static void ck(bool ok, const char *w) { if (ok) good++; else { bad++; printf("SAI %s\n", w); } fflush(stdout); }
#define OK(x) ck(SUCCEEDED(x), #x)
int main() {
    ID3D10Device *d = NULL; OK(D3D10CreateDevice(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_SDK_VERSION, &d)); if (!d) return 1;
    {
        D3D10_BUFFER_DESC desc = { 8192, D3D10_USAGE_STAGING, 0, D3D10_CPU_ACCESS_READ | D3D10_CPU_ACCESS_WRITE, 0 };
        ID3D10Buffer *stage = NULL;
        OK(d->CreateBuffer(&desc,NULL,&stage));
        if (!stage) return 1;
        for (int pass = 0; pass < 3; ++pass) {
            void *p = NULL;
            OK(stage->Map(D3D10_MAP_READ_WRITE,0,&p));
            if (!p) return 1;
            BYTE *data = (BYTE *)p;
            if (!pass) memset(data,0x52,8192);
            else if (pass == 1) data[0] = data[4095] = data[4096] = data[8191] = 7;
            else {
                bool same = true;
                for (int i = 0; i < 8192; ++i)
                    same &= data[i] == ((i == 0 || i == 4095 || i == 4096 || i == 8191) ? 7 : 0x52);
                ck(same,"Map buffer x86");
            }
            stage->Unmap();
        }
        stage->Release();
    }
#ifndef _WIN64
    {
        D3D10_TEXTURE1D_DESC desc = { 1024, 2, 1, DXGI_FORMAT_R8_UNORM, D3D10_USAGE_STAGING,
                                     0, D3D10_CPU_ACCESS_READ | D3D10_CPU_ACCESS_WRITE, 0 };
        ID3D10Texture1D *tex = NULL;
        OK(d->CreateTexture1D(&desc, NULL, &tex));
        if (!tex) return 1;
        for (int pass = 0; pass < 2; ++pass) {
            for (UINT level = 0; level < 2; ++level) {
                void *p = NULL;
                OK(tex->Map(level, pass ? D3D10_MAP_READ : D3D10_MAP_WRITE, 0, &p));
                if (!p) return 1;
                UINT n = 1024 >> level;
                if (!pass) memset(p, 19 + level, n);
                else ck(((BYTE *)p)[n-1] == 19 + level, "Texture1D x86 đúng mức mip");
            }
            tex->Unmap(0);
            tex->Unmap(1);
        }
        tex->Release();
    }
#endif
    {
        const char src[]="float4 main(float4 pos:POSITION):SV_Position{return pos;}";
        ID3D10Blob *blob=NULL,*messages=NULL;
        const char *profile=D3D10GetVertexShaderProfile(d);
        ck(profile && !strcmp(profile,"vs_4_0"),"D3D10GetVertexShaderProfile");
        OK(D3D10CompileShader(src,sizeof(src)-1,NULL,NULL,NULL,"main","vs_4_0",0,&blob,&messages));
        if (messages) messages->Release();
        if (blob) {
            ID3D10ShaderReflection *r=NULL;
            OK(D3D10ReflectShader(blob->GetBufferPointer(),blob->GetBufferSize(),&r));
            if (r) {
                struct { D3D10_SHADER_DESC desc; UINT guard; } out={};
                out.guard=123456;
                OK(r->GetDesc(&out.desc));
                ck(out.guard==123456 && out.desc.InputParameters==1 && out.desc.OutputParameters==1,"D3D10 reflection");
                r->Release();
            }
            blob->Release();
        }
    }
    Code c; op(c, 106 | 1 << 11, {}); op(c, 89, { cbuf(0, 2, ALL) }); op(c, 96, { dst(VREG, 0, X) }, { 6 }); op(c, 103, { dst(OUTPUT, 0, XYZW) }, { 1 }); op(c, 104, {}, { 1 });
    op(c, AND, { dst(TEMP, 0, X), srcr(VREG, 0, 0), immu(1, 1, 1, 1) }); op(c, 85, { dst(TEMP, 0, Y), srcr(VREG, 0, 0), immu(1, 1, 1, 1) }); op(c, UTOF, { dst(TEMP, 0, XY), srcr(TEMP, 0, ALL) });
    op(c, MAD, { dst(OUTPUT, 0, XY), srcr(TEMP, 0, ALL), cbuf(0, 0, swz(2, 3, 2, 3)), cbuf(0, 0, ALL) }); op(c, MOV, { dst(OUTPUT, 0, Z | W), imm(0, 0, 0, 1) }); op(c, RET, {});
    std::vector<BYTE> v = dxbc(1, { { "SV_VertexID", 0, 6, 1, 0, X, X } }, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 } }, c); Code f; op(f, 106 | 1 << 11, {}); op(f, 89, { cbuf(0, 2, ALL) }); op(f, 101, { dst(OUTPUT, 0, XYZW) }); op(f, MOV, { dst(OUTPUT, 0, XYZW), cbuf(0, 1, ALL) }); op(f, RET, {}); std::vector<BYTE> p = dxbc(0, { { "SV_Position", 0, 1, 3, 0, XYZW, 0 } }, { { "SV_Target", 0, 0, 3, 0, XYZW, 0 } }, f);
    ID3D10VertexShader *vs; ID3D10PixelShader *ps; OK(d->CreateVertexShader(v.data(), v.size(), &vs)); OK(d->CreatePixelShader(p.data(), p.size(), &ps));
    D3D10_TEXTURE2D_DESC td = { 16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D10_USAGE_DEFAULT, D3D10_BIND_RENDER_TARGET, 0, 0 }; ID3D10Texture2D *t, *s; OK(d->CreateTexture2D(&td, NULL, &t)); td.Usage = D3D10_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D10_CPU_ACCESS_READ; OK(d->CreateTexture2D(&td, NULL, &s)); ID3D10RenderTargetView *rt; OK(d->CreateRenderTargetView(t, NULL, &rt));
    float q[8] = { -1, 1, 1, -2, 1, 0, 0, 0.5f }; D3D10_BUFFER_DESC bd = { 32, D3D10_USAGE_DYNAMIC, D3D10_BIND_CONSTANT_BUFFER, D3D10_CPU_ACCESS_WRITE, 0 }; ID3D10Buffer *b; OK(d->CreateBuffer(&bd, NULL, &b)); void *m; OK(b->Map(D3D10_MAP_WRITE_DISCARD, 0, &m)); memcpy(m, q, 32); b->Unmap(); D3D10_BUFFER_DESC back; b->GetDesc(&back); ck(back.ByteWidth == 32, "GetDesc");
    D3D10_BLEND_DESC bl = {}; bl.BlendEnable[0] = TRUE; bl.SrcBlend = D3D10_BLEND_SRC_ALPHA; bl.DestBlend = D3D10_BLEND_INV_SRC_ALPHA; bl.BlendOp = bl.BlendOpAlpha = D3D10_BLEND_OP_ADD; bl.SrcBlendAlpha = D3D10_BLEND_ONE; bl.DestBlendAlpha = D3D10_BLEND_ZERO; for (int k = 0; k < 8; k++) bl.RenderTargetWriteMask[k] = 15; ID3D10BlendState *bs; OK(d->CreateBlendState(&bl, &bs)); D3D10_BLEND_DESC b2; bs->GetDesc(&b2); ck(!memcmp(&b2, &bl, 44) && b2.RenderTargetWriteMask[7] == 15, "BlendState::GetDesc");
    D3D10_STATE_BLOCK_MASK mask; OK(D3D10StateBlockMaskDisableAll(&mask)); OK(D3D10StateBlockMaskEnableAll(&mask)); ck(D3D10StateBlockMaskGetSetting(&mask, D3D10_DST_PREDICATION, 0), "GetSetting"); ID3D10StateBlock *sb = NULL; OK(D3D10CreateStateBlock(d, &mask, &sb));
    float z[4] = { 0, 0, 1, 1 }; d->ClearRenderTargetView(rt, z); d->OMSetRenderTargets(1, &rt, NULL); D3D10_VIEWPORT vp = { 0, 0, 16, 16, 0, 1 }; d->RSSetViewports(1, &vp); d->IASetPrimitiveTopology(D3D10_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP); d->VSSetShader(vs); d->PSSetShader(ps); d->VSSetConstantBuffers(0, 1, &b); d->PSSetConstantBuffers(0, 1, &b); d->OMSetBlendState(bs, NULL, ~0u);
    OK(sb->Capture()); d->ClearState(); ID3D10VertexShader *g; d->VSGetShader(&g); ck(!g, "ClearState"); OK(sb->Apply()); d->VSGetShader(&g); ck(g == vs, "Apply"); if (g) g->Release(); UINT nv = 1; D3D10_VIEWPORT v2 = {}; d->RSGetViewports(&nv, &v2); ck(v2.Width == 16, "viewport");
    D3D10_QUERY_DESC qd = { D3D10_QUERY_OCCLUSION, 0 }; ID3D10Query *o; OK(d->CreateQuery(&qd, &o)); o->Begin(); d->Draw(4, 0); o->End(); UINT64 n = 0; while (o->GetData(&n, 8, 0) == S_FALSE) Sleep(0); ck(n == 128, "đếm điểm");
    d->CopyResource(s, t); D3D10_MAPPED_TEXTURE2D mt = {}; OK(s->Map(0, D3D10_MAP_READ, 0, &mt)); UINT a = ((UINT *)mt.pData)[3], e = ((UINT *)mt.pData)[12]; s->Unmap(0); ck(a >> 24 == 0x80 && (a >> 16 & 255) - 0x7f < 2 && !(a >> 8 & 255) && (a & 255) - 0x7f < 2, "trộn màu"); /* 127,5 làm tròn lên hay xuống đều đúng, Mali làm tròn xuống */ printf("%08x %08x\n", a, e); ck(e == 0xffff0000, "ngoài ô");
    ID3D10Multithread *mth = NULL; OK(d->QueryInterface(__uuidof(ID3D10Multithread), (void **)&mth)); if (mth) { ck(mth->GetMultithreadProtected(), "mặc định có khóa"); mth->Release(); } IDXGIDevice *gd = NULL; OK(d->QueryInterface(__uuidof(IDXGIDevice), (void **)&gd)); if (gd) gd->Release();
    ID3D10Blob *bb = NULL; OK(D3D10CreateBlob(10, &bb)); ck(bb && bb->GetBufferSize() == 10, "blob"); if (bb) bb->Release();
    if (sb) sb->Release(); d->ClearState(); o->Release(); bs->Release(); b->Release(); rt->Release(); t->Release(); s->Release(); vs->Release(); ps->Release(); ULONG r = d->Release(); printf("lượt giữ còn %lu\n", r); ck(!r, "hết lượt giữ");
    ID3D10Device1 *d1 = NULL; typedef HRESULT (WINAPI *Mk)(IDXGIAdapter *, D3D10_DRIVER_TYPE, HMODULE, UINT, D3D10_FEATURE_LEVEL1, UINT, ID3D10Device1 **); Mk mk = (Mk)GetProcAddress(LoadLibraryA("d3d10_1.dll"), "D3D10CreateDevice1"); ck(mk != NULL, "d3d10_1.dll"); if (mk) OK(mk(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_FEATURE_LEVEL_10_1, D3D10_1_SDK_VERSION, &d1)); if (d1) { ck(d1->GetFeatureLevel() == D3D10_FEATURE_LEVEL_10_1, "mức 10.1"); d1->Release(); }
    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "d10"; RegisterClassA(&wc); HWND w = CreateWindowA("d10", "d10", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL, NULL, NULL, NULL); DXGI_SWAP_CHAIN_DESC sd = {}; sd.BufferCount = 1; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = w; sd.SampleDesc.Count = 1; sd.Windowed = TRUE;
    IDXGISwapChain *sc = NULL; OK(D3D10CreateDeviceAndSwapChain(NULL, D3D10_DRIVER_TYPE_HARDWARE, NULL, 0, D3D10_SDK_VERSION, &sd, &sc, &d)); if (sc) { ID3D10Texture2D *bk = NULL; OK(sc->GetBuffer(0, __uuidof(ID3D10Texture2D), (void **)&bk)); ID3D10RenderTargetView *rv = NULL; OK(d->CreateRenderTargetView(bk, NULL, &rv)); d->ClearRenderTargetView(rv, z); OK(sc->Present(0, 0)); rv->Release(); bk->Release(); sc->Release(); ck(d->Release() == 0, "thiết bị D3D10 có swapchain hết lượt giữ"); }
    printf("%s: %d đạt, %d sai\n", bad ? "SAI" : "đạt", good, bad); return bad != 0;
}
