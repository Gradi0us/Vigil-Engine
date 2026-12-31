#include <windows.h>
#include <d3d12.h>
#include <stdio.h>

#define ID(T, ptr) __uuidof(T), (void **)(ptr)
#define OK(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) fail(#call, hr_); } while (0)
using List = ID3D12GraphicsCommandList;
static ID3D12Device *dev;
static HANDLE ready;
static int bad;
static const UINT pitch = 512, lanes = 24, rounds = 100;

static void fail(const char *where, HRESULT hr) {
    printf("SAI %s: %08lx\nsai: %d\n", where, (unsigned long)hr, bad + 1);
    fflush(stdout);
    ExitProcess(bad + 1);
}

struct Queue {
    ID3D12CommandQueue *queue;
    ID3D12Fence *fence;
    D3D12_COMMAND_LIST_TYPE type;
    UINT64 mark = 0;

    explicit Queue(D3D12_COMMAND_LIST_TYPE t) : type(t) {
        D3D12_COMMAND_QUEUE_DESC d = {};
        d.Type = t;
        OK(dev->CreateCommandQueue(&d, ID(ID3D12CommandQueue, &queue)));
        OK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, ID(ID3D12Fence, &fence)));
    }
    void after(const Queue &other) {
        OK(queue->Wait(other.fence, other.mark));
    }
    void finish(UINT64 value) {
        if (fence->GetCompletedValue() < value) {
            OK(fence->SetEventOnCompletion(value, ready));
            if (WaitForSingleObject(ready, 5000) != WAIT_OBJECT_0) fail("fence > 5s", E_FAIL);
        }
        UINT64 got = fence->GetCompletedValue();
        if (got < value || got == ~(UINT64)0) fail("fence", E_FAIL);
    }
    ~Queue() { fence->Release(); queue->Release(); }
};

template<UINT N> struct Batch {
    ID3D12CommandAllocator *allocator = NULL;
    ID3D12CommandList *lists[N] = {};
    void begin(Queue &q) {
        if (allocator) OK(allocator->Reset());
        else OK(dev->CreateCommandAllocator(q.type, ID(ID3D12CommandAllocator, &allocator)));
    }
    List *open(Queue &q, UINT i) {
        List *l = static_cast<List *>(lists[i]);
        if (l) OK(l->Reset(allocator, NULL));
        else {
            OK(dev->CreateCommandList(0, q.type, allocator, NULL, ID(List, &l)));
            lists[i] = l;
        }
        return l;
    }
    void submit(Queue &q) {
        q.queue->ExecuteCommandLists(N, lists);
        OK(q.queue->Signal(q.fence, ++q.mark));
    }
    ~Batch() {
        for (auto l : lists) if (l) l->Release();
        if (allocator) allocator->Release();
    }
};

static ID3D12Resource *resource(D3D12_HEAP_TYPE type, UINT bytes, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES h = {};
    h.Type = type;
    D3D12_RESOURCE_DESC d = {};
    d.Height = d.SampleDesc.Count = 1;
    d.DepthOrArraySize = d.MipLevels = 1;
    if (bytes) {
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    } else {
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    ID3D12Resource *r;
    OK(dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, state, NULL, ID(ID3D12Resource, &r)));
    return r;
}

static UINT color(UINT i) { return 0xff000000u | ((i + 1) * 2654435761u); }

static ID3D12Resource *upload(UINT n, UINT stride) {
    auto r = resource(D3D12_HEAP_TYPE_UPLOAD, n * stride, D3D12_RESOURCE_STATE_GENERIC_READ);
    UINT *p;
    D3D12_RANGE empty = {};
    OK(r->Map(0, &empty, (void **)&p));
    for (UINT i = 0; i < n; ++i) p[i * stride / 4] = color(i);
    r->Unmap(0, NULL);
    return r;
}

static void verify(const char *name, ID3D12Resource *r, UINT n, UINT stride, UINT offset = 0) {
    UINT *p;
    OK(r->Map(0, NULL, (void **)&p));
    for (UINT i = 0; i < n; ++i) {
        UINT got = p[(offset + i * stride) / 4];
        if (got != color(i) && bad++ < 6)
            printf("SAI %s [%u]: %08x != %08x\n", name, i, got, color(i));
    }
    D3D12_RANGE empty = {};
    r->Unmap(0, &empty);
}

static void transition(List *l, ID3D12Resource *r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = from;
    b.Transition.StateAfter = to;
    l->ResourceBarrier(1, &b);
}

static D3D12_TEXTURE_COPY_LOCATION cell(ID3D12Resource *buffer, UINT i) {
    D3D12_TEXTURE_COPY_LOCATION c = {};
    c.pResource = buffer;
    c.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    c.PlacedFootprint.Offset = i * pitch;
    c.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 256};
    return c;
}

template<UINT N, UINT count> static void pixels(Queue &q) {
    static_assert(N == 1 || N == count, "So danh sach khong hop le");
    const auto dst = D3D12_RESOURCE_STATE_COPY_DEST, src = D3D12_RESOURCE_STATE_COPY_SOURCE;
    auto up = upload(count, pitch);
    auto out = resource(D3D12_HEAP_TYPE_READBACK, (count + N - 1) * pitch, dst);
    D3D12_TEXTURE_COPY_LOCATION tex = {};
    tex.pResource = resource(D3D12_HEAP_TYPE_DEFAULT, 0, dst);
    tex.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    Batch<N> batch;
    batch.begin(q);
    List *l = NULL;
    for (UINT i = 0; i < count; ++i) {
        if (!i || N > 1) l = batch.open(q, i);
        // Danh sách sau phải lấy đúng màu danh sách trước vừa ghi.
        if (i) {
            if (N > 1) {
                auto prev = cell(out, count + i - 1);
                l->CopyTextureRegion(&prev, 0, 0, 0, &tex, NULL);
            }
            transition(l, tex.pResource, src, dst);
        }
        auto in = cell(up, i);
        l->CopyTextureRegion(&tex, 0, 0, 0, &in, NULL);
        transition(l, tex.pResource, dst, src);
        auto result = cell(out, i);
        l->CopyTextureRegion(&result, 0, 0, 0, &tex, NULL);
        if (i + 1 == count) transition(l, tex.pResource, src, dst);
        if (N > 1 || i + 1 == count) OK(l->Close());
    }
    batch.submit(q);
    q.finish(q.mark);
    verify(N > 1 ? "ExecuteCommandLists" : "ResourceBarrier", out, count, pitch);
    if (N > 1) verify("order", out, N - 1, pitch, count * pitch);
    tex.pResource->Release();
    out->Release();
    up->Release();
}

static void exchange(Queue &direct, Queue &compute) {
    const UINT bytes = lanes * rounds * 4, depth = 4;
    auto up = upload(lanes * rounds, 4);
    auto out = resource(D3D12_HEAP_TYPE_READBACK, 2 * bytes, D3D12_RESOURCE_STATE_COPY_DEST);
    // Buffer tự về COMMON sau mỗi ExecuteCommandLists.
    auto a = resource(D3D12_HEAP_TYPE_DEFAULT, lanes * 4, D3D12_RESOURCE_STATE_COMMON);
    auto b = resource(D3D12_HEAP_TYPE_DEFAULT, lanes * 4, D3D12_RESOURCE_STATE_COMMON);
    Batch<lanes> sends[depth], replies[depth];
    for (UINT r = 0; r < rounds; ++r) {
        // Chỉ đợi trên CPU khi dùng lại bộ cấp phát.
        if (r >= depth) compute.finish(compute.mark - depth + 1);
        auto &s = sends[r % depth];
        auto &t = replies[r % depth];
        s.begin(direct);
        t.begin(compute);
        for (UINT i = 0; i < lanes; ++i) {
            UINT offset = (r * lanes + i) * 4;
            List *l = s.open(direct, i);
            if (r) l->CopyBufferRegion(out, bytes + offset - lanes * 4, b, i * 4, 4);
            l->CopyBufferRegion(a, i * 4, up, offset, 4);
            OK(l->Close());
            l = t.open(compute, i);
            l->CopyBufferRegion(out, offset, a, i * 4, 4);
            l->CopyBufferRegion(b, i * 4, a, i * 4, 4);
            OK(l->Close());
        }
        if (r) direct.after(compute);
        s.submit(direct);
        compute.after(direct);
        t.submit(compute);
    }
    direct.after(compute);
    Batch<lanes> tail;
    tail.begin(direct);
    for (UINT i = 0; i < lanes; ++i) {
        List *l = tail.open(direct, i);
        l->CopyBufferRegion(out, 2 * bytes - lanes * 4 + i * 4, b, i * 4, 4);
        OK(l->Close());
    }
    tail.submit(direct);
    direct.finish(direct.mark);
    verify("direct -> compute", out, lanes * rounds, 4);
    verify("compute -> direct", out, lanes * rounds, 4, bytes);
    a->Release();
    b->Release();
    up->Release();
    out->Release();
}

int main() {
    HMODULE lib = LoadLibraryA("d3d12.dll");
    auto create = reinterpret_cast<decltype(&D3D12CreateDevice)>(lib ? (void *)GetProcAddress(lib, "D3D12CreateDevice") : nullptr);
    if (!create) fail("D3D12CreateDevice", E_FAIL);
    OK(create(NULL, D3D_FEATURE_LEVEL_11_0, ID(ID3D12Device, &dev)));
    ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!ready) fail("CreateEvent", E_FAIL);
    {
        Queue direct(D3D12_COMMAND_LIST_TYPE_DIRECT), compute(D3D12_COMMAND_LIST_TYPE_COMPUTE);
        pixels<200, 200>(direct);
        exchange(direct, compute);
        pixels<1, 500>(direct);
    }
    CloseHandle(ready);
    dev->Release();
    printf("sai: %d\n", bad);
    return bad;
}
