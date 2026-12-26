// DirectStorage của engine: tệp và bộ nhớ đi tới bộ nhớ, buffer, ảnh, ô gạch; so từng byte với cách đọc thường, rồi đo hai đường.
// dstorage.exe [cỡ MB để đo, 0 là bỏ qua]. Giao diện khai theo tài liệu dstorage.h của Microsoft (mingw chưa có tệp này).
#include <windows.h>
#include <d3d12.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
template <class T, class U> static inline T min(T a, U b) { return a < (T)b ? a : (T)b; }

struct OPTIONS { UINT8 CompressionFormat, Reserved1[7]; UINT64 SourceType : 1, DestinationType : 7, Reserved : 48; };
struct IFile;
struct ICodec : IUnknown {
    virtual HRESULT WINAPI CompressBuffer(const void *,SIZE_T,INT,void *,SIZE_T,SIZE_T *) = 0;
    virtual HRESULT WINAPI DecompressBuffer(const void *,SIZE_T,void *,SIZE_T,SIZE_T *) = 0;
};
struct REQUEST {
    OPTIONS Options;
    union { struct { IFile *Source; UINT64 Offset; UINT32 Size; } File; struct { const void *Source; UINT32 Size; } Memory; } Source;
    union { struct { void *Buffer; UINT32 Size; } Memory; struct { ID3D12Resource *Resource; UINT64 Offset; UINT32 Size; } Buffer; struct { ID3D12Resource *Resource; UINT Sub; D3D12_BOX Region; } Texture;
        struct { ID3D12Resource *Resource; UINT First; } Multiple; struct { ID3D12Resource *Resource; D3D12_TILED_RESOURCE_COORDINATE At; D3D12_TILE_REGION_SIZE Size; } Tiles; } Destination;
    UINT32 UncompressedSize; UINT64 CancellationTag; const char *Name;
};
struct QUEUE_DESC { UINT64 SourceType; UINT16 Capacity; INT8 Priority; const char *Name; ID3D12Device *Device; };
struct QUEUE_INFO { QUEUE_DESC Desc; UINT16 Empty, UntilSubmit; };
struct ERROR_RECORD { UINT32 Count, Align; HRESULT hr; int Kind; union { struct { WCHAR File[MAX_PATH]; char Name[64]; REQUEST Request; } Request; struct { char Name[64]; UINT32 Index; } Status; }; };
struct CREQ { UINT64 Id; UINT8 Format, Reserved[3]; UINT32 Flags; UINT64 SrcSize; const void *Src; UINT64 DstSize; void *Dst; };
struct CRES { UINT64 Id; HRESULT Result; };
struct IFile : IUnknown { virtual void WINAPI Close() = 0; virtual HRESULT WINAPI GetFileInformation(BY_HANDLE_FILE_INFORMATION *) = 0; };
struct IStatus : IUnknown { virtual bool WINAPI IsComplete(UINT32) = 0; virtual HRESULT WINAPI GetHResult(UINT32) = 0; };
struct IQueue : IUnknown {
    virtual void WINAPI EnqueueRequest(const REQUEST *) = 0; virtual void WINAPI EnqueueStatus(IStatus *, UINT32) = 0; virtual void WINAPI EnqueueSignal(ID3D12Fence *, UINT64) = 0; virtual void WINAPI Submit() = 0; virtual void WINAPI CancelRequestsWithTag(UINT64, UINT64) = 0;
    virtual void WINAPI Close() = 0; virtual HANDLE WINAPI GetErrorEvent() = 0; virtual void WINAPI RetrieveErrorRecord(ERROR_RECORD *) = 0; virtual void WINAPI Query(QUEUE_INFO *) = 0; virtual void WINAPI EnqueueSetEvent(HANDLE) = 0; virtual UINT32 WINAPI GetCompressionSupport(UINT8) = 0;
};
struct IFactory : IUnknown { virtual HRESULT WINAPI CreateQueue(const QUEUE_DESC *, REFIID, void **) = 0; virtual HRESULT WINAPI OpenFile(const WCHAR *, REFIID, void **) = 0; virtual HRESULT WINAPI CreateStatusArray(UINT32, const char *, REFIID, void **) = 0; virtual void WINAPI SetDebugFlags(UINT32) = 0; virtual HRESULT WINAPI SetStagingBufferSize(UINT32) = 0; };
struct ICustom : IUnknown { virtual HANDLE WINAPI GetEvent() = 0; virtual HRESULT WINAPI GetRequests(UINT32, CREQ *, UINT32 *) = 0; virtual HRESULT WINAPI SetRequestResults(UINT32, CRES *) = 0; };
static const GUID ID_Factory = { 0x6924ea0c, 0xc3cd, 0x4826, { 0xb1, 0x0a, 0xf6, 0x4f, 0x4e, 0xd9, 0x27, 0xc1 } }, ID_File = { 0x5de95e7b, 0x955a, 0x4868, { 0xa7, 0x3c, 0x24, 0x3b, 0x29, 0xf4, 0xb8, 0xda } }, ID_Queue = { 0xcfdbd83f, 0x9e06, 0x4fda, { 0x8e, 0xa5, 0x69, 0x04, 0x21, 0x37, 0xf4, 0x9b } };
static const GUID ID_Queue1 = { 0xdd2f482c, 0x5eff, 0x41e8, { 0x9c, 0x9e, 0xd2, 0x37, 0x4b, 0x27, 0x81, 0x28 } }, ID_Status = { 0x82397587, 0x7cd5, 0x453b, { 0xa0, 0x2e, 0x31, 0x37, 0x9b, 0xd6, 0x46, 0x56 } }, ID_Custom = { 0x97179b2f, 0x2c21, 0x49ca, { 0x82, 0x91, 0x4e, 0x1b, 0xf4, 0xa1, 0x60, 0xdf } };
enum { TO_MEMORY, TO_BUFFER, TO_TEXTURE, TO_MULTI, TO_TILES };

static int bad, all;
static void want(bool ok, const char *what) { all++; if (!ok) bad++; printf("%s %s\n", ok ? "đạt" : "SAI", what); fflush(stdout); }
static void must(HRESULT r, const char *what) { if (FAILED(r)) { printf("SAI %s: %08lx\n", what, (unsigned long)r); fflush(stdout); ExitProcess(1); } }
static ID3D12Device *dev; static ID3D12CommandQueue *cq; static ID3D12CommandAllocator *ca; static ID3D12GraphicsCommandList *cl; static ID3D12Fence *fence; static UINT64 mark; static HANDLE ev;
static ID3D12Resource *buffer(UINT64 n, D3D12_HEAP_TYPE t) {
    D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = n; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; D3D12_HEAP_PROPERTIES h = {}; h.Type = t; h.CreationNodeMask = h.VisibleNodeMask = 1;
    ID3D12Resource *r; must(dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, t == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : t == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON, NULL, IID_ID3D12Resource, (void **)&r), "buffer"); return r;
}
static void wait(UINT64 v) { if (fence->GetCompletedValue() < v) { fence->SetEventOnCompletion(v, ev); if (WaitForSingleObject(ev, 60000)) { printf("SAI chờ hàng rào %d quá lâu\n", (int)v); fflush(stdout); ExitProcess(1); } } }
static void go() { must(cl->Close(), "Close"); ID3D12CommandList *l = cl; cq->ExecuteCommandLists(1, &l); cq->Signal(fence, ++mark); wait(mark); ca->Reset(); cl->Reset(ca, NULL); }
static bool same(ID3D12Resource *r, UINT64 off, const BYTE *p, UINT64 n) { ID3D12Resource *b = buffer(n, D3D12_HEAP_TYPE_READBACK); cl->CopyBufferRegion(b, 0, r, off, n); go(); BYTE *m; b->Map(0, NULL, (void **)&m); bool ok = !memcmp(m, p, n); b->Unmap(0, NULL); b->Release(); return ok; }
static REQUEST from(IFile *f, UINT64 off, UINT32 n, int to) { REQUEST r; memset(&r, 0, sizeof r); r.Options.DestinationType = to; r.Source.File.Source = f; r.Source.File.Offset = off; r.Source.File.Size = n; return r; }
static double now() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return (double)t.QuadPart / f.QuadPart; }
static SIZE_T ram() { PROCESS_MEMORY_COUNTERS m; m.cb = sizeof m; GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m); return m.WorkingSetSize; }
static volatile LONG watching; static SIZE_T peak;
static DWORD WINAPI watcher(void *) { while (watching) { SIZE_T r = ram(); if (r > peak) peak = r; Sleep(2); } return 0; }

int main(int argc, char **argv) {
    UINT megs = argc > 1 ? atoi(argv[1]) : 64; HMODULE dll = LoadLibraryA("dstorage.dll"); if (!dll) { printf("SAI không có dstorage.dll\n"); return 1; }
    HRESULT(WINAPI *get)(REFIID, void **) = (HRESULT(WINAPI *)(REFIID, void **))(void *)GetProcAddress(dll, "DStorageGetFactory"); HRESULT(WINAPI *conf)(const void *) = (HRESULT(WINAPI *)(const void *))(void *)GetProcAddress(dll, "DStorageSetConfiguration1");
    INT32 cfg[8] = {}; want(conf && conf(cfg) == S_OK, "DStorageSetConfiguration1 trước khi có factory"); cfg[7] = 1; want(conf(cfg) == (HRESULT)0x89240036, "ForceFileBuffering cần DisableBypassIO");
    IFactory *fac; must(get(ID_Factory, (void **)&fac), "DStorageGetFactory"); void *none = (void *)1; want(fac->QueryInterface(ID_File, &none) == E_NOINTERFACE && !none, "QueryInterface sai loại");
    must(D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, (void **)&dev), "D3D12CreateDevice"); D3D12_COMMAND_QUEUE_DESC qd = {}; must(dev->CreateCommandQueue(&qd, IID_ID3D12CommandQueue, (void **)&cq), "queue"); must(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator, (void **)&ca), "alloc");
    must(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ca, NULL, IID_ID3D12GraphicsCommandList, (void **)&cl), "list"); must(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence, (void **)&fence), "fence"); ev = CreateEventA(NULL, FALSE, FALSE, NULL);

    const UINT SIZE = 6 << 20; BYTE *raw = (BYTE *)malloc(SIZE); UINT32 s = 12345; for (UINT i = 0; i < SIZE; i++) { s = s * 1664525 + 1013904223; raw[i] = (BYTE)(s >> 24); }
    WCHAR path[MAX_PATH]; GetTempPathW(MAX_PATH, path); lstrcatW(path, L"ds_thu.bin"); HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD got; WriteFile(h, raw, SIZE, &got, NULL); CloseHandle(h);
    IFile *f; want(fac->OpenFile(L"C:\\khong\\co.bin", ID_File, (void **)&f) == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) || !f, "OpenFile tệp không có"); must(fac->OpenFile(path, ID_File, (void **)&f), "OpenFile");
    BY_HANDLE_FILE_INFORMATION fi; want(f->GetFileInformation(&fi) == S_OK && fi.nFileSizeLow == SIZE, "GetFileInformation");
    QUEUE_DESC d = { 0, 10, 0, "thử", dev }; IQueue *q; want(fac->CreateQueue(&d, ID_Queue1, (void **)&q) == (HRESULT)0x89240003, "CreateQueue sức chứa quá nhỏ"); d.Capacity = 0x80; d.Priority = 5; want(fac->CreateQueue(&d, ID_Queue1, (void **)&q) == (HRESULT)0x89240013, "CreateQueue mức ưu tiên sai");
    d.Priority = 0; must(fac->CreateQueue(&d, ID_Queue1, (void **)&q), "CreateQueue"); QUEUE_INFO qi; q->Query(&qi); want(qi.Empty == 0x80 && qi.UntilSubmit == 0x40 && qi.Desc.Device == dev, "Query"); IStatus *st; must(fac->CreateStatusArray(8, "trạng thái", ID_Status, (void **)&st), "CreateStatusArray");

    { // bộ nhớ và buffer, nhiều mẩu rời nhau và liền nhau
        BYTE *m = (BYTE *)calloc(1, SIZE); ID3D12Resource *b = buffer(SIZE, D3D12_HEAP_TYPE_DEFAULT), *u = buffer(SIZE, D3D12_HEAP_TYPE_UPLOAD); const UINT P = 48 * 1024 + 7;
        for (UINT at = 0; at < SIZE; at += P) { UINT n = min(P, SIZE - at); REQUEST r = from(f, at, n, TO_MEMORY); r.Destination.Memory.Buffer = m + at; r.Destination.Memory.Size = n; q->EnqueueRequest(&r); }
        for (UINT at = 0; at < SIZE; at += 1 << 20) { REQUEST r = from(f, SIZE - at - (1 << 20), 1 << 20, TO_BUFFER); r.Destination.Buffer.Resource = b; r.Destination.Buffer.Offset = at; r.Destination.Buffer.Size = 1 << 20; q->EnqueueRequest(&r); }
        REQUEST r = from(f, 0, SIZE, TO_BUFFER); r.Destination.Buffer.Resource = u; r.Destination.Buffer.Size = SIZE; q->EnqueueRequest(&r); want(!st->IsComplete(0) , "ô trạng thái lúc chưa xếp"); q->EnqueueStatus(st, 0); q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark);
        want(st->IsComplete(0) && st->GetHResult(0) == S_OK, "EnqueueStatus xong trước hàng rào đứng sau nó"); want(!memcmp(m, raw, SIZE), "tệp tới bộ nhớ, nhiều mẩu lẻ"); bool ok = true; for (UINT at = 0; at < SIZE; at += 1 << 20) ok &= same(b, at, raw + SIZE - at - (1 << 20), 1 << 20); want(ok, "tệp tới buffer của GPU");
        BYTE *um; u->Map(0, NULL, (void **)&um); want(!memcmp(um, raw, SIZE), "tệp tới buffer upload"); free(m); b->Release(); u->Release();
    }
    D3D12_RESOURCE_DESC td = {}; td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = 200; td.Height = 120; td.DepthOrArraySize = 2; td.MipLevels = 4; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; hp.CreationNodeMask = hp.VisibleNodeMask = 1;
    ID3D12Resource *t; must(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COMMON, NULL, IID_ID3D12Resource, (void **)&t), "ảnh"); D3D12_PLACED_SUBRESOURCE_FOOTPRINT lay[8]; UINT rows[8]; UINT64 rowb[8], total;
    dev->GetCopyableFootprints(&td, 0, 8, 0, lay, rows, rowb, &total); ID3D12Resource *back = buffer(total, D3D12_HEAP_TYPE_READBACK); BYTE *bm; back->Map(0, NULL, (void **)&bm);
    auto check = [&](UINT64 src, UINT hole_sub, const D3D12_BOX *hole, UINT64 hole_src, UINT hole_pitch) {
        for (UINT i = 0; i < 8; i++) { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = t; a.SubresourceIndex = i; b.pResource = back; b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint = lay[i]; cl->CopyTextureRegion(&b, 0, 0, 0, &a, NULL); } go(); bool ok = true;
        for (UINT i = 0; i < 8; i++) for (UINT y = 0; y < rows[i]; y++) for (UINT x = 0; x < rowb[i]; x++) { BYTE w = raw[src + lay[i].Offset + (UINT64)y * lay[i].Footprint.RowPitch + x]; if (hole && i == hole_sub && y >= hole->top && y < hole->bottom && x / 4 >= hole->left && x / 4 < hole->right) w = raw[hole_src + (UINT64)(y - hole->top) * hole_pitch + x - hole->left * 4]; ok &= bm[lay[i].Offset + (UINT64)y * lay[i].Footprint.RowPitch + x] == w; } return ok; };
    { REQUEST r = from(f, 1000, (UINT32)total, TO_MULTI); r.Destination.Multiple.Resource = t; q->EnqueueRequest(&r); q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark); want(check(1000, 0, NULL, 0, 0), "tệp tới mọi mức và lớp của ảnh");
      D3D12_BOX box = { 13, 9, 0, 13 + 70, 9 + 33, 1 }; r = from(f, 777, 512 * 32 + 280, TO_TEXTURE); r.Destination.Texture.Resource = t; r.Destination.Texture.Sub = 4; r.Destination.Texture.Region = box; q->EnqueueRequest(&r); q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark); want(check(1000, 4, &box, 777, 512), "tệp tới một vùng của ảnh"); }
    { // lỗi đúng kiểu, giữ lỗi đầu tiên, sự kiện lỗi
        ERROR_RECORD e; BYTE m[64]; q->RetrieveErrorRecord(&e); want(e.Count == 0 && WaitForSingleObject(q->GetErrorEvent(), 0) == WAIT_TIMEOUT, "chưa có lỗi nào");
        REQUEST r = from(f, SIZE - 10, 64, TO_MEMORY); r.Destination.Memory.Buffer = m; r.Destination.Memory.Size = 64; r.Name = "quá cuối"; q->EnqueueRequest(&r); q->EnqueueStatus(st, 1); r = from(f, 0, 64, TO_MEMORY); r.Destination.Memory.Buffer = m; r.Destination.Memory.Size = 60; q->EnqueueRequest(&r); q->EnqueueStatus(st, 2);
        r.Destination.Memory.Size = 64; q->EnqueueRequest(&r); q->EnqueueStatus(st, 3); r.Options.CompressionFormat = 1; r.UncompressedSize = 64; q->EnqueueRequest(&r); q->EnqueueStatus(st, 4); q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark);
        want(st->GetHResult(1) == (HRESULT)0x89240007 && st->GetHResult(2) == (HRESULT)0x8924000f && st->GetHResult(3) == S_OK && !memcmp(m, raw, 64), "mỗi ô trạng thái nhận đúng lỗi của nhóm mình"); printf("GDEFLATE: %08lx, mức hỗ trợ %u\n", (unsigned long)st->GetHResult(4), ((IQueue *)q)->GetCompressionSupport(1));
        want(WaitForSingleObject(q->GetErrorEvent(), 0) == WAIT_OBJECT_0, "sự kiện lỗi"); q->RetrieveErrorRecord(&e); want(e.Count == 3 && e.hr == (HRESULT)0x89240007 && e.Kind == 0 && !strcmp(e.Request.Name, "quá cuối") && e.Request.Request.Source.File.Offset == SIZE - 10, "RetrieveErrorRecord giữ lỗi đầu"); want(WaitForSingleObject(q->GetErrorEvent(), 0) == WAIT_TIMEOUT, "đọc hồ sơ xong thì sự kiện lỗi tắt");
        want(st->GetHResult(99) == (HRESULT)0x89240015, "ô trạng thái ngoài mảng");
    }
    { // hủy theo nhãn, sự kiện
        BYTE a[16] = {}, b[16] = {}; REQUEST r = from(f, 0, 16, TO_MEMORY); r.Destination.Memory.Size = 16; r.Destination.Memory.Buffer = a; r.CancellationTag = 0x11; q->EnqueueRequest(&r); r.Destination.Memory.Buffer = b; r.CancellationTag = 0x22; q->EnqueueRequest(&r); q->CancelRequestsWithTag(0xf0, 0x10);
        HANDLE x = CreateEventA(NULL, FALSE, FALSE, NULL); q->EnqueueStatus(st, 5); q->EnqueueSetEvent(x); q->Submit(); want(WaitForSingleObject(x, 20000) == WAIT_OBJECT_0, "EnqueueSetEvent"); want(st->GetHResult(5) == S_OK && a[0] == 0 && a[1] == 0 && !memcmp(b, raw, 16), "CancelRequestsWithTag bỏ đúng nhãn, không tính là lỗi");
    }
    { // nguồn trong bộ nhớ, giải nén do chương trình làm (đảo bit)
        QUEUE_DESC md = { 1, 0x80, 2, NULL, dev }; IQueue *mq; md.Priority = 0; want(fac->CreateQueue(&md, ID_Queue, (void **)&mq) == (HRESULT)0x89240024, "hàng đợi bộ nhớ chỉ nhận REALTIME"); md.Priority = 2; must(fac->CreateQueue(&md, ID_Queue, (void **)&mq), "hàng đợi bộ nhớ");
        ID3D12Resource *b = buffer(3 << 20, D3D12_HEAP_TYPE_DEFAULT); REQUEST r; memset(&r, 0, sizeof r); r.Options.SourceType = 1; r.Options.DestinationType = TO_BUFFER; r.Source.Memory.Source = raw; r.Source.Memory.Size = 2 << 20; r.Destination.Buffer.Resource = b; r.Destination.Buffer.Size = 2 << 20; mq->EnqueueRequest(&r); mq->EnqueueSignal(fence, ++mark); mq->Submit(); wait(mark); want(same(b, 0, raw, 2 << 20), "bộ nhớ tới buffer của GPU");
        {
            UINT stream[37]={0x0001fb04,5,136,3u|(0x8eu<<3)}; // Huffman tĩnh, 'A', hết
            const GUID iid={0x84ef5121,0x9b43,0x4d03,{0xb5,0xc1,0xcc,0x34,0x60,0x6b,0x26,0x2d}};
            using Create=HRESULT(WINAPI *)(UINT8,UINT32,REFIID,void **);
            Create create=(Create)(void *)GetProcAddress(dll,"DStorageCreateCompressionCodec");
            ICodec *codec=NULL;
            want(create && create(1,2,iid,(void **)&codec)==S_OK && codec,"codec GDeflate");
            if (codec) {
                SIZE_T size=99; BYTE buf[3]={1,0,2};
                want(FAILED(codec->DecompressBuffer(stream,sizeof stream,buf+1,0,&size)) && !size && !buf[1],"codec đích thiếu");
                want(codec->DecompressBuffer(stream,sizeof stream,buf+1,1,&size)==S_OK && size==1 &&
                     buf[0]==1 && buf[1]=='A' && buf[2]==2,"codec giải nén");
                stream[3]=7;
                want(FAILED(codec->DecompressBuffer(stream,sizeof stream,buf+1,1,&size)) && !size,"codec sai loại khối");
                stream[3]=3u|(0x8eu<<3);
                codec->Release();
            }
            BYTE dst[3]={1,0,2}; REQUEST z={}; z.Options.SourceType=1; z.Options.CompressionFormat=1;
            z.Source.Memory.Source=stream; z.Source.Memory.Size=sizeof stream;
            z.Destination.Memory.Buffer=dst+1; z.Destination.Memory.Size=z.UncompressedSize=1;
            mq->EnqueueRequest(&z); mq->EnqueueStatus(st,5);
            z.Source.Memory.Size=sizeof stream-1; mq->EnqueueRequest(&z); mq->EnqueueStatus(st,6);
            mq->EnqueueSignal(fence,++mark); mq->Submit(); wait(mark);
            want(st->GetHResult(5)==S_OK && dst[0]==1 && dst[1]=='A' && dst[2]==2 && st->GetHResult(6)==(HRESULT)0x89240030,"GDeflate");
            ERROR_RECORD bad; mq->RetrieveErrorRecord(&bad);
            // Ô đầu lặp A thêm 65535 lần ở khoảng cách 1, ô cuối chứa B.
            UINT pair[74]={0x0002fb04,5,136,144,stream[3],0xa3u|(65532u<<8)};
            pair[40]=3u|(0x4eu<<3);
            static BYTE out[65539]; out[0]=1; out[65538]=2;
            z.Source.Memory.Source=pair; z.Source.Memory.Size=sizeof pair;
            z.Destination.Memory.Buffer=out+1; z.Destination.Memory.Size=z.UncompressedSize=65537;
            mq->EnqueueRequest(&z); mq->EnqueueStatus(st,5);
            mq->EnqueueSignal(fence,++mark); mq->Submit(); wait(mark);
            bool valid=out[0]==1 && out[65537]=='B' && out[65538]==2;
            for (UINT i=1;i<=65536;i++) valid &= out[i]=='A';
            want(valid && st->GetHResult(5)==S_OK,"GDeflate hai ô");
            pair[3]=0xfffffffcu;
            mq->EnqueueRequest(&z); mq->EnqueueStatus(st,6);
            mq->EnqueueSignal(fence,++mark); mq->Submit(); wait(mark);
            want(st->GetHResult(6)==(HRESULT)0x89240030,"GDeflate sai vị trí ô");
            mq->RetrieveErrorRecord(&bad);
        }
        ICustom *cu; must(fac->QueryInterface(ID_Custom, (void **)&cu), "IDStorageCustomDecompressionQueue"); r = from(f, 4096, 65536, TO_BUFFER); r.Options.CompressionFormat = 0x80; r.UncompressedSize = 131072; r.Destination.Buffer.Resource = b; r.Destination.Buffer.Size = 131072; q->EnqueueRequest(&r); q->EnqueueSignal(fence, ++mark); q->Submit();
        want(WaitForSingleObject(cu->GetEvent(), 20000) == WAIT_OBJECT_0, "sự kiện giải nén"); CREQ cr[4]; UINT32 n = 0; want(cu->GetRequests(4, cr, &n) == S_OK && n == 1 && cr[0].SrcSize == 65536 && cr[0].DstSize == 131072 && cr[0].Format == 0x80, "GetRequests");
        BYTE *w = (BYTE *)malloc(131072); for (UINT i = 0; i < 131072; i++) w[i] = (BYTE)~raw[4096 + i / 2]; if (n) { for (UINT i = 0; i < 131072; i++) ((BYTE *)cr[0].Dst)[i] = (BYTE)~((const BYTE *)cr[0].Src)[i / 2]; CRES cs = { cr[0].Id, S_OK }; want(fence->GetCompletedValue() < mark && cu->SetRequestResults(1, &cs) == S_OK, "SetRequestResults"); wait(mark); want(same(b, 0, w, 131072), "dữ liệu tự giải nén tới buffer"); }
        mq->Close(); mq->EnqueueRequest(&r); ERROR_RECORD e; mq->RetrieveErrorRecord(&e); want(e.Count == 1 && e.hr == (HRESULT)0x89240010, "hàng đợi đã đóng"); mq->Release(); b->Release(); cu->Release();
    }
    { // ô gạch, khi máy có
        D3D12_FEATURE_DATA_D3D12_OPTIONS o = {}; dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof o); if (o.TiledResourcesTier) {
            D3D12_RESOURCE_DESC rd = td; rd.Width = rd.Height = 256; rd.DepthOrArraySize = rd.MipLevels = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE; ID3D12Resource *g; D3D12_HEAP_DESC hd = {}; hd.SizeInBytes = 4 * 65536; hd.Properties = hp; hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES; ID3D12Heap *hh;
            must(dev->CreateReservedResource(&rd, D3D12_RESOURCE_STATE_COMMON, NULL, IID_ID3D12Resource, (void **)&g), "ảnh gạch"); must(dev->CreateHeap(&hd, IID_ID3D12Heap, (void **)&hh), "heap"); D3D12_TILED_RESOURCE_COORDINATE at = {}; D3D12_TILE_REGION_SIZE sz = { 4, FALSE, 0, 0, 0 }; D3D12_TILE_RANGE_FLAGS fl = D3D12_TILE_RANGE_FLAG_NONE; UINT zero = 0, four = 4;
            cq->UpdateTileMappings(g, 1, &at, &sz, hh, 1, &fl, &zero, &four, D3D12_TILE_MAPPING_FLAG_NONE); cq->Signal(fence, ++mark); wait(mark); REQUEST r = from(f, 65536, 4 * 65536, TO_TILES); r.Destination.Tiles.Resource = g; r.Destination.Tiles.Size = sz; q->EnqueueRequest(&r); q->EnqueueStatus(st, 6); q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark);
            ID3D12Resource *b = buffer(4 * 65536, D3D12_HEAP_TYPE_READBACK); cl->CopyTiles(g, &at, &sz, b, 0, D3D12_TILE_COPY_FLAG_SWIZZLED_TILED_RESOURCE_TO_LINEAR_BUFFER); go(); BYTE *m; b->Map(0, NULL, (void **)&m); want(st->GetHResult(6) == S_OK && !memcmp(m, raw + 65536, 4 * 65536), "tệp tới ô gạch"); b->Release(); g->Release(); hh->Release();
        } else printf("bỏ qua ô gạch: GPU không có\n");
    }
    f->Close(); { BYTE m[4]; REQUEST r = from(f, 0, 4, TO_MEMORY); r.Destination.Memory.Buffer = m; r.Destination.Memory.Size = 4; q->EnqueueRequest(&r); q->EnqueueStatus(st, 7); q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark); want(st->GetHResult(7) == (HRESULT)0x8924000b, "tệp đã đóng"); ERROR_RECORD e; q->RetrieveErrorRecord(&e); } f->Release();

    if (megs) { // đo: cùng một tệp, cùng cỡ buffer đích, mỗi yêu cầu 1 MB
        h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); for (UINT i = 0; i < megs; i++) WriteFile(h, raw + (i % 5 << 20), 1 << 20, &got, NULL); CloseHandle(h); UINT64 n = (UINT64)megs << 20; ID3D12Resource *b = buffer(n, D3D12_HEAP_TYPE_DEFAULT); cl->CopyBufferRegion(b, 0, back, 0, 0); go(); double sec[2][3]; SIZE_T mem[2];
        for (int way = 0; way < 2; way++) {
            Sleep(3600); /* khối staging rảnh quá 3 giây được trả lại, nên hai cách xuất phát như nhau */ peak = 0; watching = 1; SIZE_T base = ram(); HANDLE th = CreateThread(NULL, 0, watcher, NULL, 0, NULL);
            for (int k = 0; k < 3; k++) { double a = now();
                if (!way) { // cách thường: đọc vào bộ nhớ của mình, memcpy vào khối upload, GPU chép. Bốn khối 8 MB bay gối nhau
                    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); BYTE *tmp = (BYTE *)VirtualAlloc(NULL, 8 << 20, MEM_COMMIT, PAGE_READWRITE); ID3D12Resource *u = buffer(32 << 20, D3D12_HEAP_TYPE_UPLOAD); BYTE *m; u->Map(0, NULL, (void **)&m); ID3D12CommandAllocator *as[4]; UINT64 at[4] = {}; for (auto &x : as) dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_ID3D12CommandAllocator, (void **)&x);
                    cl->Close(); for (UINT64 o = 0, i = 0; o < n; o += got, i = (i + 1) % 4) { wait(at[i]); as[i]->Reset(); cl->Reset(as[i], NULL); got = 0; ReadFile(h, tmp, 8 << 20, &got, NULL); if (!got) { want(false, "đo: đọc tệp"); break; } memcpy(m + (i << 23), tmp, got); cl->CopyBufferRegion(b, o, u, i << 23, got); cl->Close(); ID3D12CommandList *l = cl; cq->ExecuteCommandLists(1, &l); cq->Signal(fence, at[i] = ++mark); } wait(mark); cl->Reset(ca, NULL);
                    for (auto x : as) x->Release(); u->Release(); VirtualFree(tmp, 0, MEM_RELEASE); CloseHandle(h);
                } else { fac->OpenFile(path, ID_File, (void **)&f); for (UINT64 o = 0; o < n; o += 1 << 20) { REQUEST r = from(f, o, 1 << 20, TO_BUFFER); r.Destination.Buffer.Resource = b; r.Destination.Buffer.Offset = o; r.Destination.Buffer.Size = 1 << 20; q->EnqueueRequest(&r); } q->EnqueueSignal(fence, ++mark); q->Submit(); wait(mark); f->Release(); }
                sec[way][k] = now() - a; }
            watching = 0; WaitForSingleObject(th, INFINITE); CloseHandle(th); mem[way] = peak > base ? peak - base : 0; want(same(b, n - (1 << 20), raw + ((megs - 1) % 5 << 20), 1 << 20) && same(b, 0, raw, 1 << 20), way ? "đo: DirectStorage đúng dữ liệu" : "đo: cách thường đúng dữ liệu");
        }
        for (int w = 0; w < 2; w++) { double best = min(sec[w][0], min(sec[w][1], sec[w][2])); printf("%s: %.0f MB/s, RAM thêm lúc cao nhất %.1f MB\n", w ? "DirectStorage" : "ReadFile + memcpy + upload", megs / best, mem[w] / 1048576.0); } b->Release();
    }
    { // nhiều luồng cùng xếp vào hai hàng đợi, hàng chỉ có 128 chỗ nên phải chờ nhau
        static IQueue *qs[2]; static IFile *file; static const BYTE *data; static volatile LONG wrong; qs[0] = q; data = raw; d.Priority = 1; d.Name = "hai"; must(fac->CreateQueue(&d, ID_Queue1, (void **)&qs[1]), "hàng đợi hai"); h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(h, raw, SIZE, &got, NULL); CloseHandle(h); must(fac->OpenFile(path, ID_File, (void **)&file), "OpenFile lần hai");
        HANDLE th[4]; for (UINT_PTR k = 0; k < 4; k++) th[k] = CreateThread(NULL, 0, [](void *p) -> DWORD {
            UINT32 id = (UINT32)(UINT_PTR)p, x = id * 77 + 1; IQueue *w = qs[id & 1]; const int N = 400, P = 3000; BYTE *m = (BYTE *)calloc(N, P); UINT64 *at = (UINT64 *)calloc(N, 8); HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
            for (int k = 0; k < N; k++) { x = x * 1664525 + 1013904223; at[k] = (x >> 8) % ((6 << 20) - P); REQUEST r = from(file, at[k], P, TO_MEMORY); r.Destination.Memory.Buffer = m + k * P; r.Destination.Memory.Size = P; w->EnqueueRequest(&r); if (k % 50 == 49) { w->EnqueueSetEvent(e); w->Submit(); if (WaitForSingleObject(e, 30000)) InterlockedIncrement(&wrong); } }
            for (int k = 0; k < N; k++) if (memcmp(m + k * P, data + at[k], P)) InterlockedIncrement(&wrong); free(m); free(at); CloseHandle(e); return 0; }, (void *)k, 0, NULL);
        for (HANDLE t2 : th) { WaitForSingleObject(t2, 60000); CloseHandle(t2); } want(!wrong, "bốn luồng, hai hàng đợi, 1.600 yêu cầu"); file->Release(); qs[1]->Release();
    }
    st->Release(); q->Release(); fac->Release(); DeleteFileW(path); printf("%s %d mục, sai %d\n", bad ? "HỎNG" : "ĐẠT", all, bad); return bad != 0;
}
