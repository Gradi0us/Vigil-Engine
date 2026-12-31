// Beacon Bay, a small Win64 D3D11 guest. No arguments to play, --test for parity.
// Build with tools/build_r40_play.cmd. The guest needs no DLLs beside Windows APIs.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <r40_play_vs.h>
#include <r40_play_ps.h>

extern "C" { int _fltused = 0; }
constexpr int W=960, H=540, X=494, Y=64, Pitch=106;
constexpr UINT Gold=0xffdf84, Ink=0x10223a, Ice=0xb3f5ed, White=0xfff6dc;
constexpr UINT solutions[]={0x0420,0x1009,0x1248,0x2105,0x8991,0x6381,0x5970,0xe635};
struct Game { UINT level, lights, moves; };
static Game game;
static bool done, testing;
static HWND window;
static ID3D11Device *device;
static ID3D11DeviceContext *dc;
static IDXGISwapChain *swap;
static ID3D11Texture2D *back, *readback;
static ID3D11RenderTargetView *target;
static ID3D11Buffer *vertices;

static void log(const char *s) {
    DWORD bytes;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),s,(DWORD)lstrlenA(s),&bytes,nullptr);
}
#define CHECK(code, expr) do { if (!(expr)) {log("FAIL r40_play " #code " " #expr "\n"); ExitProcess(code);} } while (0)

static UINT cross(int i) {
    UINT b=1u<<i;
    return (b | ((b&0x7777)<<1) | ((b&0xeeee)>>1) | (b<<4) | (b>>4)) & 0xffff;
}
static void start(UINT level) {
    game={level,0xffff,0};
    for (int i=0; i<16; ++i)
        if (solutions[level] & (1u<<i)) game.lights^=cross(i);
}
static void tap(int x,int y) {
    if (x>=36 && x<270 && y>=436 && y<500) {
        start(game.lights==0xffff ? (game.level+1)%_countof(solutions) : game.level);
    } else if (x>=294 && x<428 && y>=436 && y<500) {
        done=true;
    } else if (x>=X && y>=Y && x<X+4*Pitch && y<Y+4*Pitch && game.lights!=0xffff) {
        game.lights^=cross((x-X)/Pitch + 4*((y-Y)/Pitch));
        if (game.moves<999) ++game.moves;
    }
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if (msg==WM_CLOSE || msg==WM_DESTROY) { done=true; return 0; }
    if (msg==WM_KEYDOWN && wp==VK_ESCAPE) { done=true; return 0; }
    if (msg==WM_LBUTTONDOWN) {
        tap((short)LOWORD(lp),(short)HIWORD(lp));
        return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}

static void init() {
    WNDCLASSW wc={};
    wc.lpfnWndProc=proc;
    wc.lpszClassName=L"R40BeaconBay";
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    CHECK(10,RegisterClassW(&wc));
    const DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_VISIBLE;
    RECT box={0,0,W,H};
    CHECK(11,AdjustWindowRect(&box,style,FALSE));
    window=CreateWindowExW(0,wc.lpszClassName,L"Beacon Bay",style,30,30,
                            box.right-box.left,box.bottom-box.top,nullptr,nullptr,wc.hInstance,nullptr);
    CHECK(12,window);
    DXGI_SWAP_CHAIN_DESC desc={};
    desc.BufferDesc.Width=W;
    desc.BufferDesc.Height=H;
    desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.SampleDesc.Count=1;
    desc.BufferCount=1;
    desc.OutputWindow=window;
    desc.Windowed=TRUE;
    D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
    CHECK(13,SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
        0,&level,1,D3D11_SDK_VERSION,&desc,&swap,&device,nullptr,&dc)));
    CHECK(14,SUCCEEDED(swap->GetBuffer(0,__uuidof(ID3D11Texture2D),(void**)&back)));
    CHECK(15,SUCCEEDED(device->CreateRenderTargetView(back,nullptr,&target)));
    if (testing) {
        D3D11_TEXTURE2D_DESC rd={W,H,1,1,desc.BufferDesc.Format,{1,0},
                                  D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0};
        CHECK(16,SUCCEEDED(device->CreateTexture2D(&rd,nullptr,&readback)));
    }
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11InputLayout *layout;
    const D3D11_INPUT_ELEMENT_DESC elements[]={
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,8,D3D11_INPUT_PER_VERTEX_DATA,0}};
    CHECK(17,SUCCEEDED(device->CreateVertexShader(vsBytes,sizeof vsBytes,nullptr,&vs)));
    CHECK(18,SUCCEEDED(device->CreatePixelShader(psBytes,sizeof psBytes,nullptr,&ps)));
    CHECK(19,SUCCEEDED(device->CreateInputLayout(elements,2,vsBytes,sizeof vsBytes,&layout)));
    dc->VSSetShader(vs,nullptr,0);
    dc->PSSetShader(ps,nullptr,0);
    dc->IASetInputLayout(layout);
    dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    vs->Release(); ps->Release(); layout->Release();
    D3D11_VIEWPORT vp={0,0,W,H,0,1};
    dc->RSSetViewports(1,&vp);
    D3D11_BUFFER_DESC bd={32768*12,D3D11_USAGE_DYNAMIC,D3D11_BIND_VERTEX_BUFFER,D3D11_CPU_ACCESS_WRITE,0,0};
    CHECK(20,SUCCEEDED(device->CreateBuffer(&bd,nullptr,&vertices)));
}

struct Vertex { float x,y; UINT color; };
static_assert(sizeof(Vertex)==12,"input layout");
static Vertex *out;
static UINT count;
static UINT rgba(UINT rgb) {
    return 0xff000000u | (rgb>>16) | (rgb&0xff00) | ((rgb&255)<<16);
}
static Vertex point(int x,int y,UINT c) { return {(float)x,(float)y,rgba(c)}; }
static void tri(Vertex a,Vertex b,Vertex c) {
    CHECK(21,count+3<=32768);
    out[count++]=a; out[count++]=b; out[count++]=c;
}
static void wash(int x,int y,int w,int h,UINT top,UINT bottom) {
    Vertex a=point(x,y,top),b=point(x+w,y,top),c=point(x+w,y+h,bottom),d=point(x,y+h,bottom);
    tri(a,b,c); tri(a,c,d);
}
static void rect(int x,int y,int w,int h,UINT col) { wash(x,y,w,h,col,col); }
static void jewel(int x,int y,int r,UINT c) {
    Vertex a=point(x,y-r,c),b=point(x+r,y,c),d=point(x-r,y,c),e=point(x,y+r,c);
    tri(a,b,e); tri(a,e,d);
}
static void bevel(int x,int y,int w,int h,int r,UINT c) {
    rect(x+r,y,w-r*2,h,c);
    for (int side=0;side<2;++side) {
        int x0=x+side*w,x1=x0+(side?-r:r);
        rect(min(x0,x1),y+r,r,h-r*2,c);
        for (int j=0;j<2;++j) {
            int y0=y+j*h,y1=y0+(j?-r:r);
            tri(point(x1,y0,c),point(side==j?x1:x0,y1,c),point(side==j?x0:x1,y1,c));
        }
    }
}
static void label(int x,int y,int s,const char *p,UINT c) {
    // Five columns, least significant bit at the top.
    static const BYTE glyph[][5]={
        {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
        {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
        {65,65,127,65,65},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
        {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
        {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
        {63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},{99,20,8,20,99},
        {3,4,120,4,3},{97,81,73,69,67},
        {62,81,73,69,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
        {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
        {54,73,73,73,54},{38,73,73,73,62}};
    for (;*p;++p,x+=6*s) {
        if (*p==' ') continue;
        int i=*p>='A'?*p-'A':26+*p-'0';
        for (int col=0;col<5;++col)
            for(int row=0;row<7;++row)
                if (glyph[i][col]&(1<<row)) rect(x+col*s,y+row*s,s,s,c);
    }
}
static void scene(UINT tick) {
    wash(0,0,W,240,0x0e1833,0x704064);
    wash(0,240,W,82,0x704064,0xff926b);
    for(int j=1;j<=78;++j) {
        int x=(j*313)%W,y=(j*41)%266;
        if (x<437 && y<172) continue;
        jewel(x,y,((tick+j*3)%47<3)?3:1,White);
    }
    // Sun and coastal headlands.
    for (int y=-62;y<=42;y+=2) {
        int r=0;
        while (r*r+y*y<62*62) ++r;
        if (y<15 || (y+1)%8>1) rect(234-r,280+y,2*r,2,y<0?Gold:0xffb372);
    }
    for (int i=0;i<11;++i) {
        int x=i*64-80,h=55+(i*23%49);
        if(x>90 && x<310) continue;
        tri(point(x-120,322,0x432f57),point(x,322-h,0x48325d),point(x+125,322,0x432f57));
    }
    wash(0,322,W,218,0x324065,0x0a182c);
    for (int j=0;j<70;++j) {
        int x=(37*j+(int)(tick%60))%455;
        rect(x,326+(j*17)%94,10+(j*31)%42,2,x>160 && x<265?0xf59f78:0x446384);
    }
    // Lighthouse with a pulsing lantern.
    rect(83,265,34,56,White); rect(83,281,34,13,0xf97155);
    rect(93,302,12,19,Ink); rect(76,258,48,8,Ink);
    rect(86,235,28,23,Ink); rect(91,240,18,18,(tick%30<5)?White:Gold);
    tri(point(76,235,Ink),point(100,215,Ink),point(124,235,Ink));
    rect(99,207,2,12,Ink);
    tri(point(-50,351,Ink),point(96,315,Ink),point(182,351,Ink));
    rect(0,350,182,5,Ink);
    const bool win=game.lights==0xffff;
    label(39,43,6,"BEACON BAY",0x0b1528);
    label(39,39,6,"BEACON BAY",White);
    label(40,108,3,win?"ALL BEACONS LIT":"LIGHT ALL 16 BEACONS",win?Gold:Ice);
    label(40,150,2,win?"THE BAY IS SAFE":"TAP TO FLIP A CROSS",White);
    bevel(36,436,234,64,10,win?Gold:Ice);
    label(36+(win?66:72),457,3,win?(game.level==7?"REPLAY":"NEXT"):"RESET",Ink);
    bevel(294,436,134,64,10,0x344963); label(326,457,3,"QUIT",White);
    bevel(474,14,464,512,16,0x0c1c33);
    char stage[]="BAY 1 OF 8";
    stage[4]=(char)('1'+game.level);
    label(502,35,3,stage,Ice);
    char score[]="MOVES 000";
    for(UINT j=0,n=game.moves;j<3;++j,n/=10) score[8-j]=(char)('0'+n%10);
    label(754,35,3,score,White);
    for(int i=0;i<16;++i) {
        int x=X+Pitch*(i%4)+Pitch/2,y=Y+Pitch*(i/4)+Pitch/2;
        bool on=(game.lights&(1<<i))!=0;
        bevel(x-48,y-46,96,96,12,on?0xae624f:0x162d48);
        bevel(x-48,y-50,96,96,12,on?0xffad69:0x355573);
        bevel(x-45,y-47,90,90,10,on?Gold:0x1e3856);
        if (on) {
            jewel(x,y,28,0xffad69);
            rect(x-3,y-33,6,66,White); rect(x-33,y-3,66,6,White);
            jewel(x,y,22,White);
        } else {
            jewel(x,y,20,0x577996);
            jewel(x,y,15,Ink);
        }
    }
    for(UINT j=0;j<8;++j) rect(506+j*51,499,43,6,j<=game.level?Ice:0x2e4760);
}

static void frame(UINT tick) {
    D3D11_MAPPED_SUBRESOURCE map={};
    CHECK(22,SUCCEEDED(dc->Map(vertices,0,D3D11_MAP_WRITE_DISCARD,0,&map)));
    out=(Vertex*)map.pData;
    count=0;
    scene(tick);
    dc->Unmap(vertices,0);
    UINT stride=sizeof(Vertex),offset=0;
    dc->IASetVertexBuffers(0,1,&vertices,&stride,&offset);
    dc->OMSetRenderTargets(1,&target,nullptr);
    dc->Draw(count,0);
    dc->OMSetRenderTargets(0,nullptr,nullptr);
    if (testing) {
        dc->CopyResource(readback,back);
        CHECK(23,SUCCEEDED(dc->Map(readback,0,D3D11_MAP_READ,0,&map)));
        CHECK(24,map.pData && map.RowPitch>=4*W);
        for (int i=0;i<16;++i) {
            int x=X+Pitch*(i%4)+Pitch/2,y=Y+Pitch*(i/4)+Pitch/2;
            UINT *row=(UINT*)((BYTE*)map.pData+y*map.RowPitch);
            CHECK(25,row[x]==rgba((game.lights&(1u<<i))?White:Ink));
        }
        dc->Unmap(readback,0);
    }
    CHECK(26,SUCCEEDED(swap->Present(0,0)));
}

static void pump() {
    MSG m;
    while (PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
        if (m.message==WM_QUIT) { done=true; return; }
        DispatchMessageW(&m);
    }
}
static void click(int x,int y) {
    CHECK(30,PostMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y)));
    CHECK(31,PostMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(x,y)));
    pump();
}
static void checkpoint() {
    // The parity harness gives every invocation a private working directory.
    // CREATE_NEW prevents overwriting an existing file if run manually.
    const wchar_t path[]=L"r40_play.tmp";
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    CHECK(40,f!=INVALID_HANDLE_VALUE);
    DWORD n=0;
    bool wrote=WriteFile(f,&game,sizeof game,&n,nullptr) && n==sizeof game;
    bool closed=CloseHandle(f)!=FALSE;
    start(0);
    f=CreateFileW(path,GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    bool loaded=f!=INVALID_HANDLE_VALUE && ReadFile(f,&game,sizeof game,&n,nullptr) && n==sizeof game;
    if(f!=INVALID_HANDLE_VALUE) closed=CloseHandle(f) && closed;
    CHECK(41,DeleteFileW(path));
    CHECK(42,wrote && closed && loaded);
}
static void test() {
    CHECK(32,game.lights==0xb3cd);
    frame(0);
    click(653,223);
    CHECK(33,game.lights==0xb1bf && game.moves==1);
    frame(1);
    checkpoint();
    CHECK(43,game.level==0 && game.lights==0xb1bf && game.moves==1);
    click(759,329);
    CHECK(34,game.lights==0xffff && game.moves==2);
    frame(2);
    click(150,464);
    CHECK(35,game.level==1 && game.moves==0 && game.lights!=0xffff && !done);
    frame(3);
    click(334,464);
    CHECK(36,done);
    log("PASS r40_play clicks=4 moves=2 won=1 save_load=1 frames=4 pixels=64 presents=4\n");
}
extern "C" void entry() {
    const wchar_t *arg=GetCommandLineW();
    bool quote=false;
    while (*arg && (quote || *arg>L' ')) {
        if (*arg==L'"') quote=!quote;
        ++arg;
    }
    while (*arg && *arg<=L' ') ++arg;
    testing=lstrcmpW(arg,L"--test")==0;
    CHECK(2,testing || !*arg);
    start(0);
    init();
    if(testing) test();
    else while(!done) {
        pump();
        if(done) break;
        frame(GetTickCount()/100);
        Sleep(50);
    }
    dc->ClearState();
    if(readback) readback->Release();
    vertices->Release(); target->Release(); back->Release();
    swap->Release(); dc->Release(); device->Release();
    DestroyWindow(window);
    ExitProcess(0);
}
