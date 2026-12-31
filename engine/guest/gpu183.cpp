// x64 Windows reference and Vigil guest. Build with cl /EHsc /O2 /MT gpu183.cpp d3d11.lib dxgi.lib
// A shared mapping carries only the duplicated NT handle. Pixels must cross via DXGI.
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr,"FAIL pid=%lu line=%d %s win32=%lu\n",GetCurrentProcessId(),__LINE__,#expr,GetLastError()); return 1; } } while(0)
// AcquireSync may return positive WAIT_TIMEOUT or WAIT_ABANDONED, so SUCCEEDED isn't sufficient.
#define HR(expr) do { HRESULT status = (expr); if (status!=S_OK) { fprintf(stderr,"FAIL pid=%lu line=%d %s hr=%08lx\n",GetCurrentProcessId(),__LINE__,#expr,status); return 2; } } while(0)

#ifdef R31_STRESS
constexpr unsigned W=127, H=61, rounds=64;
constexpr DXGI_FORMAT pixelFormat=DXGI_FORMAT_B8G8R8A8_UNORM;
#else
constexpr unsigned W=37, H=19, rounds=1;
constexpr DXGI_FORMAT pixelFormat=DXGI_FORMAT_R8G8B8A8_UNORM;
#endif
static DWORD pixel(unsigned x, unsigned y, unsigned phase) {
    return 0xff000000u | (phase << 16) | (y << 8) | x;
}

struct Fixture {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<IDXGIKeyedMutex> mutex;

    int init(HANDLE incoming) {
#ifdef R39_REQUIRE_111
        const D3D_FEATURE_LEVEL required = D3D_FEATURE_LEVEL_11_1;
        D3D_FEATURE_LEVEL actual = D3D_FEATURE_LEVEL_9_1;
        HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&required,1,
            D3D11_SDK_VERSION,&device,&actual,&ctx));
        CHECK(actual==required && device->GetFeatureLevel()==required);
#else
        HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
            D3D11_SDK_VERSION,&device,nullptr,&ctx));
#endif
        if (incoming) {
            ComPtr<ID3D11Device1> d;
            HR(device.As(&d));
            HR(d->OpenSharedResource1(incoming,IID_PPV_ARGS(&tex)));
            CHECK(CloseHandle(incoming));
        } else {
            D3D11_TEXTURE2D_DESC desc={};
            desc.Width=W; desc.Height=H;
            desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
            desc.Format=pixelFormat;
            desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
            desc.MiscFlags=D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX|D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
            HR(device->CreateTexture2D(&desc,nullptr,&tex));
        }
        HR(tex.As(&mutex));
        return 0;
    }
    void write(unsigned phase) {
        DWORD pixels[H][W];
        for (unsigned y=0;y<H;y++) for (unsigned x=0;x<W;x++) pixels[y][x]=pixel(x,y,phase);
        ctx->UpdateSubresource(tex.Get(),0,nullptr,pixels,sizeof pixels[0],0);
        ctx->Flush();
    }
    int verify(unsigned phase) {
        D3D11_TEXTURE2D_DESC desc={};
        tex->GetDesc(&desc);
        CHECK(desc.Width==W && desc.Height==H && desc.Format==pixelFormat);
        desc.BindFlags=desc.MiscFlags=0;
        desc.Usage=D3D11_USAGE_STAGING;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> stage;
        HR(device->CreateTexture2D(&desc,nullptr,&stage));
        ctx->CopyResource(stage.Get(),tex.Get());
        D3D11_MAPPED_SUBRESOURCE mapped={};
        HR(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&mapped));
        unsigned errors=0;
        for (unsigned y=0;y<H;y++) {
            auto row=(const DWORD*)((const BYTE*)mapped.pData+y*mapped.RowPitch);
            for (unsigned x=0;x<W;x++) errors+=row[x]!=pixel(x,y,phase);
        }
        ctx->Unmap(stage.Get(),0);
        if (errors) { fprintf(stderr,"FAIL phase=%u mismatches=%u\n",phase,errors); return 3; }
        return 0;
    }
};
int main(int argc,char **argv) {
    Fixture f;
    if (argc==3) {
        HANDLE ready=OpenEventA(SYNCHRONIZE,FALSE,argv[1]);
        CHECK(ready && WaitForSingleObject(ready,30000)==WAIT_OBJECT_0);
        CloseHandle(ready);
        HANDLE box=OpenFileMappingA(FILE_MAP_READ,FALSE,argv[2]);
        CHECK(box);
        auto view=(const HANDLE*)MapViewOfFile(box,FILE_MAP_READ,0,0,sizeof(HANDLE));
        CHECK(view);
        HANDLE incoming=*view;
        UnmapViewOfFile(view); CloseHandle(box);
        CHECK(incoming && f.init(incoming)==0);
        CHECK(f.mutex->AcquireSync(0,0)==WAIT_TIMEOUT);
        for(unsigned i=1;i<2*rounds;i+=2){
            HR(f.mutex->AcquireSync(i,5000));
            CHECK(f.verify(i)==0);
            f.write(i+1);
            HR(f.mutex->ReleaseSync(i+1));
        }
        return 0;
    }
    CHECK(argc==1 && f.init(nullptr)==0);
    HR(f.mutex->AcquireSync(0,5000));
    f.write(1);
    HR(f.mutex->ReleaseSync(1));
    ComPtr<IDXGIResource1> resource;
    HR(f.tex.As(&resource));
    HANDLE nt=nullptr;
    HR(resource->CreateSharedHandle(nullptr,DXGI_SHARED_RESOURCE_READ|DXGI_SHARED_RESOURCE_WRITE,nullptr,&nt));
    char eventName[96],mapName[96],file[MAX_PATH],cmd[2*MAX_PATH];
    snprintf(eventName,sizeof eventName,"Local\\VigilGPU183Event_%lu",GetCurrentProcessId());
    snprintf(mapName,sizeof mapName,"Local\\VigilGPU183Map_%lu",GetCurrentProcessId());
    HANDLE ready=CreateEventA(nullptr,TRUE,FALSE,eventName);
    CHECK(ready && GetLastError()!=ERROR_ALREADY_EXISTS);
    HANDLE box=CreateFileMappingA(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,4096,mapName);
    CHECK(box && GetLastError()!=ERROR_ALREADY_EXISTS);
    auto view=(HANDLE*)MapViewOfFile(box,FILE_MAP_WRITE,0,0,sizeof(HANDLE));
    CHECK(view);
    DWORD n=GetModuleFileNameA(nullptr,file,MAX_PATH);
    CHECK(n && n<MAX_PATH);
    snprintf(cmd,sizeof cmd,"\"%s\" %s %s",file,eventName,mapName);
    STARTUPINFOA si={sizeof si};
    PROCESS_INFORMATION pi={};
    CHECK(CreateProcessA(file,cmd,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi));
    CloseHandle(pi.hThread);
    BOOL copied=DuplicateHandle(GetCurrentProcess(),nt,pi.hProcess,view,0,FALSE,DUPLICATE_SAME_ACCESS);
    DWORD error=copied?0:GetLastError();
    CloseHandle(nt);
    CHECK(SetEvent(ready));
    if(copied) for(unsigned i=2;i<2*rounds;i+=2){
        HR(f.mutex->AcquireSync(i,15000));
        CHECK(f.verify(i)==0);
        f.write(i+1);
        HR(f.mutex->ReleaseSync(i+1));
    }
    CHECK(WaitForSingleObject(pi.hProcess,45000)==WAIT_OBJECT_0);
    DWORD result;
    CHECK(GetExitCodeProcess(pi.hProcess,&result));
    CloseHandle(pi.hProcess); CloseHandle(ready);
    UnmapViewOfFile(view); CloseHandle(box);
    if (!copied) { fprintf(stderr,"FAIL DuplicateHandle win32=%lu\n",error); return 4; }
    CHECK(result==0);
    HR(f.mutex->AcquireSync(2*rounds,5000));
    CHECK(f.verify(2*rounds)==0);
    HR(f.mutex->ReleaseSync(0));
#ifdef R31_STRESS
    printf("QA714 level=%x rounds=%u pixels=%u checks=%u failures=0 blocked=0\n",f.device->GetFeatureLevel(),rounds,2*rounds*W*H,2*rounds);
#else
    printf("PASS processes=2 NT_handle=1 keys=0,1,2,0 wrong_key_timeout=1 pixels_checked=%u\n",2*W*H);
#endif
    return 0;
}
