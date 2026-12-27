// COPY nạp cùng lúc, DIRECT phải thấy đủ cả lô qua fence dù không có Present.
static void t_load_burst(void) {
    enum { N = 17, W = 64, STRIDE = 256 * (W/4) };
    static BYTE bytes[N*STRIDE];
    for (UINT i = 0; i < sizeof bytes; i++) bytes[i] = (BYTE)(i*37 + i/STRIDE*13 + (i>>8));
    auto src = upload(bytes,sizeof bytes), dst = readback(sizeof bytes);
    D3D12_COMMAND_QUEUE_DESC desc = {};
    desc.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    ID3D12CommandQueue *copy = NULL;
    ID3D12Fence *done = NULL;
    if (!src || !dst || !OK(dev->CreateCommandQueue(&desc,ID(ID3D12CommandQueue,&copy))) ||
        !OK(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,ID(ID3D12Fence,&done)))) return;
    ID3D12CommandList *batch[N];
    ID3D12Resource *images[N];
    ID3D12CommandAllocator *alloc[N];
    const DXGI_FORMAT fmt = DXGI_FORMAT_BC3_UNORM;
    for (UINT i = 0; i < N; i++) {
        ID3D12GraphicsCommandList *cmd = NULL;
        images[i] = make(texdesc(W,W,fmt),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COMMON);
        if (!images[i] || !OK(dev->CreateCommandAllocator(desc.Type,ID(ID3D12CommandAllocator,&alloc[i]))) ||
            !OK(dev->CreateCommandList(0,desc.Type,alloc[i],NULL,ID(ID3D12GraphicsCommandList,&cmd)))) return;
        D3D12_TEXTURE_COPY_LOCATION a = {}, b = {};
        a.pResource = images[i];
        a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        b.pResource = src;
        b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        b.PlacedFootprint.Offset = i*STRIDE;
        b.PlacedFootprint.Footprint = {fmt,W,W,1,256};
        cmd->CopyTextureRegion(&a,0,0,0,&b,NULL);
        if (!OK(cmd->Close())) return;
        batch[i] = cmd;
    }
    copy->ExecuteCommandLists(N,batch);
    if (!OK(copy->Signal(done,1)) || !OK(queue->Wait(done,1))) return;
    auto clone = make(texdesc(W,W,fmt),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
    if (!clone) return;
    for (UINT i = 0; i < N; i++) {
        barrier(images[i],D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        tex_out(images[i],0,dst,i*STRIDE,W,W,256,fmt);
    }
    list->CopyResource(clone,images[N-1]);
    barrier(clone,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    run();
    BYTE *p = NULL;
    if (!OK(dst->Map(0,NULL,(void **)&p))) return;
    bool same = done->GetCompletedValue() >= 1;
    for (UINT i = 0; i < N*STRIDE; i += 256)
        same &= !memcmp(p+i,bytes+i,W/4*16);
    check(same,"COPY 17 ảnh BC3, fence rồi DIRECT đọc đúng từng byte");
    dst->Unmap(0,NULL);
    // Đọc ngược BC chỉ kiểm tra bản gốc. Vẽ bản sao để kiểm tra cả ảnh GPU.
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0 };
    D3D12_ROOT_PARAMETER param[] = { table(&range) };
    D3D12_STATIC_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxLOD = 100;
    auto root = root_make(1,param,1,&sampler);
    if (!root) return;
    auto pipe = pso_make(root,ps_tex());
    if (!pipe) return;
    for (UINT i = 0; i < 2; i++) dev->CreateShaderResourceView(clone,NULL,vat(20+i));
    clear(0,0,0,0);
    target();
    list->SetGraphicsRootSignature(root);
    list->SetDescriptorHeaps(1,&views);
    list->SetPipelineState(pipe);
    list->SetGraphicsRootDescriptorTable(0,gat(20));
    list->DrawInstanced(6,1,15,0);
    grab();
    gpu_dump();
    Sleep(1300); // Đủ một kỳ nap/s sau khi hết việc.
    pipe->Release(); root->Release(); clone->Release();
    for (UINT i = 0; i < N; i++) { batch[i]->Release(); alloc[i]->Release(); images[i]->Release(); }
    done->Release(); copy->Release(); src->Release(); dst->Release();
}
