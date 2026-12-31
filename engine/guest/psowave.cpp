// Build -DEMIT_DXBC once on Windows and run in an empty working directory.
// Recompile with -I<that-directory>. Both platforms then use identical DXBC.
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdint.h>
enum { VARIANTS=128, LANES=6, DATA_BYTES=VARIANTS*4 };
#define TRY(x) do { HRESULT hr=(x); if (FAILED(hr)) { printf("ERR line=%d hr=%08lx\n",__LINE__,hr); fflush(stdout); ExitProcess(2); } } while(0)
#define ID(T,p) __uuidof(T),(void**)&p
#ifdef EMIT_DXBC
int main() {
    FILE *f=fopen("psowave_bytes.h","w");
    if (!f) return 1;
    for (unsigned i=0;i<VARIANTS;i++) {
        char src[256]; ID3DBlob *code=nullptr;
        snprintf(src,sizeof src,"RWByteAddressBuffer dst:register(u0); [numthreads(1,1,1)] void main(){dst.Store(%u,%uu);}",4*i,0x5a0000u+i*517u);
        TRY(D3DCompile(src,strlen(src),nullptr,nullptr,nullptr,"main","cs_5_0",0,0,&code,nullptr));
        fprintf(f,"static const unsigned char v%u[]={",i);
        for (size_t j=0;j<code->GetBufferSize();j++) fprintf(f,"%u,",((const BYTE*)code->GetBufferPointer())[j]);
        fprintf(f,"};\n"); code->Release();
    }
    fprintf(f,"static const D3D12_SHADER_BYTECODE variants[]={\n");
    for (unsigned i=0;i<VARIANTS;i++) fprintf(f,"{v%u,sizeof v%u},\n",i,i);
    fprintf(f,"};\n");
    return fclose(f)!=0;
}
#else
#include "psowave_bytes.h"
static ID3D12Device *dev;
static ID3D12RootSignature *root;
static ID3D12PipelineState *objects[LANES][VARIANTS];
static HANDLE start, ready;
static volatile LONG entered;
static DWORD WINAPI build(LPVOID arg) {
    int lane=(int)(intptr_t)arg;
    if (InterlockedIncrement(&entered)==LANES) SetEvent(ready);
    if (WaitForSingleObject(start,5000)!=WAIT_OBJECT_0) ExitProcess(9);
    for (int i=0;i<VARIANTS;i++) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC p={};
        p.pRootSignature=root;
        p.CS=variants[i];
        TRY(dev->CreateComputePipelineState(&p,ID(ID3D12PipelineState,objects[lane][i])));
    }
    return 0;
}
static ID3D12Resource* buffer(bool read) {
    D3D12_HEAP_PROPERTIES h={}; h.Type=read?D3D12_HEAP_TYPE_READBACK:D3D12_HEAP_TYPE_DEFAULT;
    h.CreationNodeMask=h.VisibleNodeMask=1;
    D3D12_RESOURCE_DESC d={}; d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width=DATA_BYTES; d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if(!read) d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ID3D12Resource* p;
    TRY(dev->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,
        read?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,ID(ID3D12Resource,p)));
    return p;
}
int main() {
    TRY(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,ID(ID3D12Device,dev)));
    D3D12_ROOT_PARAMETER param={}; param.ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    D3D12_ROOT_SIGNATURE_DESC r={1,&param,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ID3DBlob *blob;
    TRY(D3D12SerializeRootSignature(&r,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr));
    TRY(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),ID(ID3D12RootSignature,root)));
    blob->Release();
    ID3D12CommandQueue *q; ID3D12CommandAllocator *a; ID3D12GraphicsCommandList *cl; ID3D12Fence *f;
    D3D12_COMMAND_QUEUE_DESC desc={};
    TRY(dev->CreateCommandQueue(&desc,ID(ID3D12CommandQueue,q)));
    TRY(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,ID(ID3D12CommandAllocator,a)));
    TRY(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,a,nullptr,ID(ID3D12GraphicsCommandList,cl)));
    TRY(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,ID(ID3D12Fence,f)));
    auto u=buffer(false), back=buffer(true);
    HANDLE done=CreateEventA(nullptr,TRUE,FALSE,nullptr);
    start=CreateEventA(nullptr,TRUE,FALSE,nullptr); ready=CreateEventA(nullptr,TRUE,FALSE,nullptr);
    HANDLE lanes[LANES];
    for (int i=0;i<LANES;i++)
        if(!(lanes[i]=CreateThread(nullptr,0,build,(LPVOID)(intptr_t)i,0,nullptr))) return 3;
    if(WaitForSingleObject(ready,5000)) return 4;
    LARGE_INTEGER freq,t0,t1,t2,t3;
    QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&t0);
    SetEvent(start);
    if(WaitForMultipleObjects(LANES,lanes,TRUE,12000)!=WAIT_OBJECT_0) return 5;
    QueryPerformanceCounter(&t1);
    cl->SetComputeRootSignature(root);
    cl->SetComputeRootUnorderedAccessView(0,u->GetGPUVirtualAddress());
    // Reverse order forces the newest pipeline through the demand path.
    for (int i=VARIANTS-1;i>=0;i--) {
        cl->SetPipelineState(objects[i%LANES][i]);
        cl->Dispatch(1,1,1);
    }
    QueryPerformanceCounter(&t2);
    D3D12_RESOURCE_BARRIER b={}; b.Transition.pResource=u;
    b.Transition.StateBefore=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    b.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
    cl->ResourceBarrier(1,&b); cl->CopyBufferRegion(back,0,u,0,DATA_BYTES);
    TRY(cl->Close()); ID3D12CommandList *batch[]={cl}; q->ExecuteCommandLists(1,batch);
    TRY(q->Signal(f,1)); TRY(f->SetEventOnCompletion(1,done));
    if (WaitForSingleObject(done,6000)) return 6;
    QueryPerformanceCounter(&t3);
    UINT *ptr; int bad=0;
    TRY(back->Map(0,nullptr,(void**)&ptr));
    for (UINT i=0;i<VARIANTS;i++) if (ptr[i]!=0x5a0000u+i*517u) bad++;
    back->Unmap(0,nullptr);
    auto us=[&](LARGE_INTEGER x,LARGE_INTEGER y){return (long long)((y.QuadPart-x.QuadPart)*1000000/freq.QuadPart);};
    printf("PSO requests=%d unique=%d bad=%d submit_us=%lld record_us=%lld total_us=%lld gpu_wait_us=%lld\n",
        LANES*VARIANTS,VARIANTS,bad,us(t0,t1),us(t1,t2),us(t0,t3),us(t2,t3));
    fflush(stdout);
    for(int i=0;i<LANES;i++) {
        CloseHandle(lanes[i]);
        for (auto p:objects[i]) p->Release();
    }
    CloseHandle(done); CloseHandle(start); CloseHandle(ready);
    f->Release(); cl->Release(); a->Release(); q->Release();
    u->Release(); back->Release(); root->Release(); dev->Release();
    return bad?7:0;
}
#endif
