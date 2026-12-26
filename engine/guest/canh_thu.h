#pragma once
// Cùng một cảnh và cùng phép đo cho hai API.
namespace SceneTest {
enum { SceneWidth = 1280, H = 720, N = 9 };
static const DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
static const char *flat =
    "float4 main(uint i:SV_VertexID):SV_Position {"
    "return float4(i==1?3:-1,i==2?-3:1,0.5,1);}";
// Sau chia w, cạnh trái của tam giác nằm đúng tại x = 0 trong NDC.
static const char *perspective =
    "float4 main(uint i:SV_VertexID):SV_Position {float w=1+i;"
    "return float4(i==1?2.0:0.0,i==2?-3.0:1.0,0.5,1.0)*w;}";
static const char *paint =
    "float4 main(float4 p:SV_Position):SV_Target {return float4(1,0,0,saturate(p.z*2));}";
static const char *varyingVS =
    "struct V {float4 p:SV_Position; noperspective float u:TEXCOORD0;};"
    "V main(uint i:SV_VertexID){ V o; float w=1+i;"
    "o.p=float4(i==1?3:-1,i==2?-3:1,0.5,1)*w; o.u=i==1?2:0;return o;}";
static const char *varyingPS =
    "float4 main(float4 p:SV_Position,noperspective float u:TEXCOORD0):SV_Target {return float4(u>=0.5?1:0,0,0,saturate(p.z*2));}";
static const char *glyph =
    "float4 main(float4 p:SV_Position):SV_Target {int2 q=int2(p.xy);"
    "return float4(0,(q.x==2||q.x==9||q.y==7)&&q.x>=2&&q.x<=9&&q.y>=2&&q.y<=13?1:0,0,1);}";
static const char *post =
    "Texture2D<float4> t:register(t0); float4 main(float4 p:SV_Position):SV_Target {"
    "uint w,h;t.GetDimensions(w,h);int2 q=int2(p.xy*float2(w,h)/float2(1280,720));"
    "return t.Load(int3(q,0));}";
static const char *hud =
    "Texture2D<float4> t:register(t0);float4 main(float4 p:SV_Position):SV_Target {"
    "return t.Load(int3(int2(p.xy)-int2(32,32),0));}";

static IDXGISwapChain3 *chain(IUnknown *owner,bool compute = false) {
    HMODULE dx = LoadLibraryA("dxgi.dll");
    typedef HRESULT (WINAPI *Factory)(REFIID,void **);
    Factory makeFactory = dx ? (Factory)(void *)GetProcAddress(dx,"CreateDXGIFactory1") : NULL;
    IDXGIFactory1 *factory = NULL;
    if (!makeFactory || FAILED(makeFactory(__uuidof(IDXGIFactory1),(void **)&factory))) return NULL;
    DXGI_SWAP_CHAIN_DESC d = {};
    d.BufferDesc.Width = SceneWidth; d.BufferDesc.Height = H; d.BufferDesc.Format = format;
    d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    if (compute) d.BufferUsage |= DXGI_USAGE_UNORDERED_ACCESS;
    d.BufferCount = 2; d.Windowed = TRUE; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    d.OutputWindow = CreateWindowA("STATIC","Optics",WS_VISIBLE|WS_POPUP,0,0,SceneWidth,H,NULL,NULL,NULL,NULL);
    IDXGISwapChain *base = NULL;
    IDXGISwapChain3 *out = NULL;
    if (d.OutputWindow && SUCCEEDED(factory->CreateSwapChain(owner,&d,&base))) {
        base->QueryInterface(__uuidof(IDXGISwapChain3),(void **)&out);
        base->Release();
    }
    factory->Release();
    return out;
}
static void verify(const void *pixels, UINT pitch) {
    bool text = true, edge = true;
    for (int y = 0; y < H; y++) {
        const UINT *row = (const UINT *)((const BYTE *)pixels + y*pitch);
        int boundary = -1;
        for (int x = 0; x < SceneWidth; x++) {
            if (boundary < 0 && (row[x]&255) >= 128) boundary = x;
            if (x >= 32 && x < 48 && y >= 32 && y < 48) {
                bool ink = x >= 34 && x <= 41 && y >= 34 && y <= 45 && (x == 34 || x == 41 || y == 39);
                if (text && row[x] != (ink ? 0xff00ff00u : 0xff000000u)) {
                    printf("HUD x=%d y=%d rgba=%08x\n",x,y,row[x]);
                    text = false;
                }
            }
            if (edge && ((x < SceneWidth/2-1 && (row[x]&255) >= 128) || (x > SceneWidth/2 && (row[x]&255) < 128))) {
                printf("edge mismatch x=%d y=%d rgba=%08x\n",x,y,row[x]);
                edge = false;
            }
        }
        if (!y || y == 39 || y == H/2 || y == H-1)
            printf("edge y=%d x=%d expected=640 pixels[638..641]=%08x %08x %08x %08x\n",
                   y,boundary,row[638],row[639],row[640],row[641]);
    }
    check(text,"chữ H khớp từng byte");
    check(edge,"biên cảnh lệch tối đa một pixel");
}
}
