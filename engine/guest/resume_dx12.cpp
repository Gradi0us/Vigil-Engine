// Flip-model DX12 guest for android_dxgi_cycle.c. No third-party DLLs.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <stdio.h>
#define OK(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) { \
    printf("ERR line=%d hr=%08lx\n", __LINE__, (unsigned long)hr_); fflush(stdout); return 1; } } while (0)
#define IID(T, obj) __uuidof(T), (void **)&(obj)
int main() {
    HWND window = CreateWindowA("STATIC", "D3D12 surface cycle", WS_POPUP | WS_VISIBLE,
        0, 0, 640, 360, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!window) return 2;
    IDXGIFactory4 *factory;
    ID3D12Device *dev;
    ID3D12CommandQueue *queue;
    ID3D12CommandAllocator *alloc;
    ID3D12GraphicsCommandList *list;
    ID3D12DescriptorHeap *heap;
    ID3D12Fence *fence;
    ID3D12Resource *image[2];
    IDXGISwapChain1 *chain;
    IDXGISwapChain3 *swap;
    OK(CreateDXGIFactory1(IID(IDXGIFactory4, factory)));
    OK(D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, IID(ID3D12Device, dev)));
    D3D12_COMMAND_QUEUE_DESC qd = {};
    OK(dev->CreateCommandQueue(&qd, IID(ID3D12CommandQueue, queue)));
    OK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID(ID3D12CommandAllocator, alloc)));
    OK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, NULL, IID(ID3D12GraphicsCommandList, list)));
    OK(list->Close());
    D3D12_DESCRIPTOR_HEAP_DESC hd = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
    OK(dev->CreateDescriptorHeap(&hd, IID(ID3D12DescriptorHeap, heap)));
    OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID(ID3D12Fence, fence)));
    DXGI_SWAP_CHAIN_DESC1 sd = {};
    sd.Width = 640; sd.Height = 360; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    OK(factory->CreateSwapChainForHwnd(queue, window, &sd, NULL, NULL, &chain));
    OK(chain->QueryInterface(IID(IDXGISwapChain3, swap)));
    const UINT step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const D3D12_CPU_DESCRIPTOR_HANDLE base = heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < 2; i++) {
        OK(swap->GetBuffer(i, IID(ID3D12Resource, image[i])));
        dev->CreateRenderTargetView(image[i], NULL, {base.ptr + step * i});
    }
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!event) return 3;
    unsigned draws = 0, occluded = 0;
    DWORD start = GetTickCount();
    while (GetTickCount() - start < 18000) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        if (GetFileAttributesA("C:\\done.txt") != INVALID_FILE_ATTRIBUTES) break;
        UINT i = swap->GetCurrentBackBufferIndex();
        if (i >= 2) return 4;
        OK(alloc->Reset());
        OK(list->Reset(alloc, NULL));
        D3D12_RESOURCE_BARRIER b = {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = image[i];
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        list->ResourceBarrier(1, &b);
        FLOAT color[4] = { draws & 1 ? .875f : .125f, .25f, .625f, 1.f };
        list->ClearRenderTargetView({base.ptr + step * i}, color, 0, NULL);
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        list->ResourceBarrier(1, &b);
        OK(list->Close());
        ID3D12CommandList *cmd[] = {list};
        queue->ExecuteCommandLists(1, cmd);
        HRESULT show = swap->Present(0, 0);
        OK(show);
        if (show == DXGI_STATUS_OCCLUDED) occluded++;
        OK(queue->Signal(fence, ++draws));
        if (fence->GetCompletedValue() < draws) {
            OK(fence->SetEventOnCompletion(draws, event));
            if (WaitForSingleObject(event, 4000) != WAIT_OBJECT_0) return 5;
        }
        Sleep(8);
    }
    OK(dev->GetDeviceRemovedReason());
    printf("QA DX12 draws=%u occluded=%u fence=%llu\n", draws, occluded, (unsigned long long)fence->GetCompletedValue());
    fflush(stdout);
    CloseHandle(event);
    image[0]->Release(); image[1]->Release();
    swap->Release(); chain->Release(); fence->Release(); heap->Release();
    list->Release(); alloc->Release(); queue->Release(); dev->Release(); factory->Release();
    DestroyWindow(window);
    return draws > 20 ? 0 : 7;
}
