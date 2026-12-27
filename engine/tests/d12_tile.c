// gcc -std=gnu11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections tests/d12_tile.c canh.c -Wl,--gc-sections -o d12_tile
#define VG_PLAIN_MALLOC
#include "../nt_d3d12.c"
#include <assert.h>
void gpu_group(const GpuMem *m, unsigned group) { (void)m; (void)group; }
void gpu_touch(const GpuMem *m) { (void)m; } // sổ VRAM không dùng trong bài này
_Atomic u8 vg_opt[OPT_COUNT];
_Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT];

// Gắn lại SRV sau khi ghi phải làm mất quyền chọn bản nhỏ.
static void scene_slots(void) {
    static SceneList trace;
    static SceneHistory h;
    List l = { .scene = &trace, .tracing = 1, .nrt = 1, .topo = 4, .nvp = 1, .nsc = 1 };
    Res color = { .serial = 1, .d = {.dim=3,.samples=1,.layers=1,.mips=1} };
    Res z = color, back = color;
    z.serial = 2; back.serial = 3;
    Desc views[] = {
        {.kind=D_IMAGE,.type=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,.h=4,.off=1,.size=1280ull+(720ull<<32)},
        {.kind=D_IMAGE,.type=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,.h=5,.off=4,.size=16ull+(16ull<<32)}
    };
    DHeap heap = {.at=views,.d.n=2};
    Pipe pipe = {0};
    Pso p = {.pp=&pipe,.nrt=1,.projection=SC_PERSPECTIVE};
    Root root = {0};
    l.root[0] = &root; l.pso = &p;
    l.rt[0] = (Desc){.h=1,.res=&color,.off=1280,.size=720};
    l.ds = (Desc){.h=2,.res=&z,.off=1280,.size=720};
    l.vp[0] = (VkViewport){0,0,1280,720,0,1};
    l.sc[0].extent = (VkExtent2D){1280,720};
    u64 args[4] = {3,1,0,0};
    for (int i = 0; i < 4; i++) count_draw(&l,args,false);
    l.ds = (Desc){0}; l.rt[0].res = &back;
    p.projection = SC_FLAT; p.reads = SC_LOAD | SC_DIMENSIONS;
    RsParam param = {.nr=1};
    RsRange range = {.n=1};
    root.d = (RootDesc){.np=1,.nr=1,.p=&param,.r=&range};
    l.heap[0] = &heap;
    count_draw(&l,args,false);
    p.alpha = true; p.reads = SC_LOAD; l.push[0][0] = 1;
    l.sc[0].extent = (VkExtent2D){16,16};
    count_draw(&l,args,false);
    assert(!trace.fallback && trace.log.n == 6 && trace.state[4].push[0] == 0);
    SceneImage out = {3,0,0,1280,720};
    for (int i = 0; i < 3; i++) {
        scene_submit12(&h.frame,&l);
        ScenePlan plan = scene_select(&h,out,1072,482,4,67);
        assert((plan.w == 858) == (i == 2));
    }
    scene_submit12(&h.frame,&l);
    assert(scene_matches(&h,out,1072,482,4,67));
    h.frame.n = 0;
    views[0].off = 6;
    scene_submit12(&h.frame,&l);
    assert(!scene_matches(&h,out,1072,482,4,67));
    // Cùng ranh giới, thay hậu kỳ bằng Dispatch có một SRV và một UAV.
    views[0].off = 1; h.frame.n = 0; trace.log.n = 4;
    Desc storage[2] = {views[0],{.kind=D_IMAGE,.type=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                 .h=6,.off=3,.size=1280ull+(720ull<<32)}};
    DHeap cs_heap = {.at=storage,.d.n=2};
    RsRange ranges[2] = {{.n=1},{.type=1,.n=1,.off=1}};
    RsParam pair = {.nr=2};
    Root cs_root = {.d={.np=1,.nr=2,.p=&pair,.r=ranges}};
    Pso cs = {.pp=&pipe,.compute=true,.tx=8,.ty=8};
    l.root[1] = &cs_root; l.heap[0] = &cs_heap; l.pso = &cs;
    scene_dispatch12(&l,(u64[]){160,90,1});
    l.heap[0] = &heap; l.pso = &p;
    count_draw(&l,args,false);
    for (int i = 0; i < 3; i++) {
        scene_submit12(&h.frame,&l);
        assert(h.frame.draws[4].flags == SC_COMPUTE && h.frame.draws[4].writer[0] == 3);
        ScenePlan plan = scene_select(&h,out,1072,482,4,67);
        assert((plan.w == 858) == (i == 2));
    }
    storage[1].off = 8;
    scene_submit12(&h.frame,&l);
    assert(!scene_matches(&h,out,1072,482,4,67));
    free(trace.state);
}

// Mô phỏng cấp phát, không cần máy hỗ trợ sparse.
static int blocks;
bool gpu_alloc(Dev *v, const VkMemoryRequirements *q, int kind, bool linear, bool dedicated,
               VkImage image, VkBuffer buffer, GpuMem *out) {
    static uintptr_t next;
    assert(!v && kind==MEM_GPU && linear && !dedicated && !image && !buffer);
    *out=(GpuMem){.mem=(VkDeviceMemory)(++next),.size=q->size};
    blocks++;
    return true;
}
void gpu_free(Dev *v, GpuMem *m) { assert(!v && m->mem); blocks--; }
static void ram_chunks(void) {
    HeapChunk c[8]={0};
    Device dev={0};
    RamItem item={0};
    MemHeap h={.o.dev=&dev,.chunks=c,.detail=&item,.need={128<<20,65536,1}};
    VkMemoryRequirements q={65536,65536,1};
    assert(chunk_place(&h,0,q) && chunk_place(&h,65536,q));
    assert(blocks==1 && item.allocated==BUFFER_CHUNK);
    assert(chunk_place(&h,BUFFER_CHUNK,q) && blocks==2);
    q.size*=2;
    assert(chunk_place(&h,BUFFER_CHUNK-65536,q));
    VkDeviceMemory mem=c[0].mem.mem;
    assert(blocks==1 && item.allocated==2*BUFFER_CHUNK && c[1].first==0);
    assert(chunk_place(&h,BUFFER_CHUNK,q) && mem==c[0].mem.mem);
    assert(chunk_place(&h,5*BUFFER_CHUNK-65536,q) && c[5].first==4);
    assert(chunk_whole(&h) && blocks==1 && h.mem.size==h.need.size);
    assert(chunk_place(&h,3*BUFFER_CHUNK,q) && blocks==1);
    gpu_free(NULL,&h.mem);
    assert(!blocks);
}
static void ram_alias(void) {
    RamItem *h=detail_add((RamRow){.heap=1,.type=1,.req=1024});
    RamRow row={.heap=1,.type=1,.dim=1,.mode=1,.off=128,.req=256,.payload=240};
    RamItem *a=detail_add(row);
    row.off=256;
    RamItem *b=detail_add(row);
    row.off=768;
    RamItem *c=detail_add(row);
    RamItem *img=detail_add((RamRow){.dim=3,.fmt=28,.type=1,.req=4096,.payload=1024});
    assert(h && a && b && c && img);
    Res r={.detail=img};
    detail_touch(&r,1);
    detail_touch(&r,4);
    char *s=NULL;
    size_t len=0;
    FILE *f=open_memstream(&s,&len);
    assert(f);
    d12_detail(f);
    fclose(f);
    assert(strstr(s,"placed_union=640 used_pct=62.50"));
    assert(strstr(s,"n=3 req=768 payload=720"));
    assert(strstr(s,"delta=3072 no_copy=0 no_read_rt=4096 no_view_or_read_rt=0 untouched=0"));
    free(s);
    detail_drop(b); detail_drop(h); detail_drop(img); detail_drop(a); detail_drop(c);
    assert(!detail_count && !details);
}
// Giữ khóa đến khi hết chỗ để buộc bên ghi đi qua nhánh hàng đầy.
static void *take_full(void *arg) {
    Device *d = arg;
    pthread_mutex_lock(&d->mu);
    Queue *q = d->queues;
    assert(d->pending == DISPATCH_MAX && d->urgent);
    for (unsigned i = 0; i < DISPATCH_MAX; i++) {
        QOp *o = q->head;
        assert(o && o->v == i);
        q->head = o->next;
        free(o);
    }
    assert(!q->head);
    q->tail = &q->head;
    d->pending = d->queued_buffers = 0;
    d->urgent = false;
    pthread_cond_broadcast(&d->cv);
    pthread_mutex_unlock(&d->mu);
    return NULL;
}
static void full_fifo(void) {
    static Device d = { .threaded = true, .threshold = 8, .mu = PTHREAD_MUTEX_INITIALIZER,
        .cv = PTHREAD_COND_INITIALIZER, .dispatch = PTHREAD_COND_INITIALIZER };
    Queue q = {0};
    q.tail = &q.head;
    d.queues = &q;
    pthread_t t;
    pthread_mutex_lock(&d.mu);
    assert(!pthread_create(&t, NULL, take_full, &d));
    for (unsigned i = 0; i <= DISPATCH_MAX; i++) {
        dispatch_reserve(&d);
        QOp *o = calloc(1, sizeof *o);
        assert(o);
        o->v = i;
        dispatch_append(&d, &q, o);
        assert(d.pending <= DISPATCH_MAX);
    }
    assert(d.full_count == 1 && d.pending == 1 && q.head && q.head->v == DISPATCH_MAX);
    free(q.head);
    d.queues = NULL;
    pthread_mutex_unlock(&d.mu);
    pthread_join(t, NULL);
}
// Chưa có mẫu timestamp, mỗi danh sách nén sẽ chiếm trọn hạn mức.
u64 load_cost(VkCommandBuffer cb) { (void)cb; return UINT64_MAX; }
static void copy_fence(void) {
    static Device d;
    Fence done = {0}, other = {0};
    QOp signal = {.kind=OP_SIGNAL, .f=&done, .v=7};
    QOp wait = {.kind=OP_WAIT, .f=&other, .v=7};
    QOp *batch = calloc(1,sizeof *batch + 17*sizeof *batch->cb);
    assert(batch);
    batch->kind = OP_RUN;
    batch->n = 17;
    batch->next = &signal;
    Queue direct = {.head=&wait}, copy = {.type=3, .head=batch, .next=&direct};
    d.queues = &copy;
    const u64 now = 1000000000;
    assert(copy_slice(&d,batch,now) == 17);
    load_frame(&d.load,now);
    batch->cursor = copy_slice(&d,batch,now);
    assert(batch->cursor == 1 && !copy_slice(&d,batch,now));
    wait.f = &done;
    wait.v = 8;
    assert(!copy_slice(&d,batch,now));
    wait.v = 7;
    assert(copy_slice(&d,batch,now) == 16);
    direct.head = NULL;
    assert(!copy_slice(&d,batch,now));
    Waiter event = {.v=7};
    done.wait = &event;
    assert(copy_slice(&d,batch,now) == 16);
    done.wait = NULL;
    signal.polled = true;
    assert(copy_slice(&d,batch,now) == 16);
    signal.polled = false;
    assert(copy_slice(&d,batch,now+LOAD_IDLE_NS) == 16);
    free(batch);
    d.queues = NULL;
}
int main(void) {
    copy_fence();
    full_fifo();
    ram_chunks();
    ram_alias();
    vg_opt[OPT_MEM_STALE] = 1;
    RamItem *cold = detail_add((RamRow){.serial=7,.dim=3,.rt=1});
    RamItem *warm = detail_add((RamRow){.serial=4103,.dim=3});
    warm->row.last_table = cold->row.last_table = now_ns() - 60000000000ll;
    _Atomic u32 ids[] = {7,0,4103};
    DHeap dh = {.image_ids=ids,.d.n=3};
    RsRange range = {.off=1,.n=~0u};
    detail_table(&dh,1,&(RootDesc){.r=&range},&(RsParam){.nr=1});
    char *log=NULL; size_t length=0;
    FILE *out=open_memstream(&log,&length);
    d12_detail(out); fclose(out);
    assert(strstr(log,"cold60 id=7 rt=1") && !strstr(log,"cold60 id=4103"));
    free(log); detail_drop(cold); detail_drop(warm);
    detail_table(&dh,1,&(RootDesc){.r=&range},&(RsParam){.nr=1});
    vg_opt[OPT_MEM_STALE] = 0;
    assert(back_flags12(0x20) == 1 && back_flags12(0x60) == 1);
    assert(back_flags12(0x420) == 5 && back_flags12(0x460) == 5);
    scene_slots();
    assert(ia_primitives(5, 6) == 4 && ia_primitives(4, 6) == 2);
    assert(!ia_primitives(5, 1) && ia_primitives(13, 8) == 2 && ia_primitives(36, 12) == 3);
    Pso p = { .stages = VK_SHADER_STAGE_VERTEX_BIT };
    List stats = { .nstats = 2, .topo = 4, .pso = &p };
    count_draw(&stats, (u64[]){6,1,0,0}, false);
    assert(stats.soft_stat[1].value[0] == 6 && stats.soft_stat[1].value[1] == 2);
    stats.nstats = 1;
    stats.topo = 5;
    count_draw(&stats, (u64[]){6,3,0,0}, false);
    assert(stats.soft_stat[0].value[0] == 24 && stats.soft_stat[0].value[1] == 14);
    assert(stats.soft_stat[0].value[2] == 24 && stats.soft_stat[0].value[7] == 0);
    assert(stats.soft_stat[1].value[2] == 6);
    assert(stats.soft_stat[0].value[5] == 14);
    p.discard = true;
    count_draw(&stats, (u64[]){6,1,0,0}, false);
    assert(stats.soft_stat[0].value[5] == 14);
    p.threads = 64;
    count_dispatch(&stats, 2, 3, 4);
    assert(stats.soft_stat[0].value[10] == 1536 && !stats.soft_stat[1].value[10]);
    u32 ps[] = {
        0x50, 27, 0x04000064, 0x101032, 1, 1, 0x04001858, 0x107000, 2, 0x5555,
        0x0500001b, 0x100032, 0, 0x101e46, 1, 0x05000036, 0x100082, 0, 0x4001, 0,
        0x0700002d, 0x1000f2, 3, 0x100e46, 0, 0x107e46, 2
    };
    assert(tile_shader(ps, COUNT(ps)) == 3);
    ps[19] = 1; assert(!tile_shader(ps, COUNT(ps))); // mip khác
    ps[19] = 0; ps[23] ^= 0x10; assert(!tile_shader(ps, COUNT(ps))); // khác tọa độ
    assert(!tile_shader(ps, COUNT(ps) - 1));
    // Texture2D.Load(int3(position.xy, 0)), ps_5_0 có hai từ mở rộng.
    u32 load[] = {
        0x50, 32, 0x04001858, 0x107000, 2, 0x5555, 0x04002064, 0x101032, 0, 1,
        0x0500001b, 0x100032, 0, 0x101046, 0, 0x08000036, 0x1000c2, 0, 0x4002, 0, 0, 0, 0,
        0x8900002d, 0x800000c2, 0x155543, 0x1020f2, 0, 0x100e46, 0, 0x107e46, 2
    };
    assert(tile_shader(load, COUNT(load)) == 3);
    load[24] = 0x80000201; assert(!tile_shader(load, COUNT(load)));

    List l = { .tile = true, .stats = true, .nrt = 1, .pass_nrt = 1 };
    DxFmt f = { .bytes = 8 }; Res r = { .own = true, .f = &f, .serial = 1, .d.samples = 4 };
    Desc d = { .res = &r, .h = 7 };
    assert(tile_barrier(&l, &r, 0x800, 0x400));
    assert(!tile_barrier(&l, &r, 8, 0x400));
    assert(!tile_barrier(&l, &r, 0x800, 0x80));
    l.rt[0] = d; assert(!tile_barrier(&l, &r, 0x800, 0x400));

    VkRenderingAttachmentInfo a = attach(&d, VK_ATTACHMENT_LOAD_OP_LOAD, NULL);
    VkRenderingInfo i = { .renderArea.extent = { 8, 16 }, .layerCount = 2, .colorAttachmentCount = 1, .pColorAttachments = &a };
    tile_pass(&l, &i, &d, NULL, CUT_COPY);
    assert(l.tally.cuts[CUT_COPY] == 1 && l.tally.load == 8192 && l.tally.store == 8192);
    tile_overwrite(&l, &r, 8, 1); assert(!l.tally.can_store);
    tile_overwrite(&l, &r, 7, 1); tile_overwrite(&l, &r, 7, 1); assert(l.tally.can_store == 1);
    l.kill = l.discard = &r; l.kill_view = 7; l.kill_aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    tile_ops(&l, &d, &a, VK_IMAGE_ASPECT_STENCIL_BIT);
    assert(a.loadOp == VK_ATTACHMENT_LOAD_OP_DONT_CARE && a.storeOp == VK_ATTACHMENT_STORE_OP_STORE);
    tile_ops(&l, &d, &a, VK_IMAGE_ASPECT_DEPTH_BIT);
    assert(a.storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE);
    return 0;
}
