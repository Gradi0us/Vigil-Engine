// Included once in nt_d3d11.c, after the regular SM5 translator.
// Offline DXBC generated from this HLSL with Windows SDK 10.0.26100.0.
// fxc /T <stage>_5_0 /E <stage> /O3 /Qstrip_debug /Qstrip_reflect /Fo <stage>.cso probe.hlsl
/*
RWByteAddressBuffer outLo : register(u1);
RWByteAddressBuffer outHi : register(u63);
struct Vertex { float4 pos: SV_Position; float value: TEXCOORD; };
Vertex vs(uint id: SV_VertexID) {
    Vertex v;
    float2 p = float2((id << 1) & 2, id & 2);
    v.pos = float4(p * float2(2,-2) + float2(-1,1),0.5,1);
    v.value = 1.0;
    outLo.Store(4*(id+1), 7+id);
    outHi.InterlockedAdd(4, id+1);
    return v;
}
float4 ps(Vertex v): SV_Target { return float4(v.value,0,1,1); }
*/
static const u32 r39_vs[] = {
    0x43425844,0xea588a90,0x04c130dc,0x9262f9ec,0xead14312,0x00000001,0x00000278,0x00000004,
    0x00000030,0x00000064,0x000000bc,0x00000268,0x4e475349,0x0000002c,0x00000001,0x00000008,
    0x00000020,0x00000000,0x00000006,0x00000001,0x00000000,0x00000101,0x565f5653,0x65747265,
    0x00444978,0x4e47534f,0x00000050,0x00000002,0x00000008,0x00000038,0x00000000,0x00000001,
    0x00000003,0x00000000,0x0000000f,0x00000044,0x00000000,0x00000000,0x00000003,0x00000001,
    0x00000e01,0x505f5653,0x7469736f,0x006e6f69,0x43584554,0x44524f4f,0xababab00,0x58454853,
    0x000001a4,0x00010050,0x00000069,0x0100086a,0x0300009d,0x0011e000,0x00000001,0x0300009d,
    0x0011e000,0x0000003f,0x04000060,0x00101012,0x00000000,0x00000006,0x04000067,0x001020f2,
    0x00000000,0x00000001,0x03000065,0x00102012,0x00000001,0x02000068,0x00000001,0x0a00001e,
    0x00100032,0x00000000,0x00101006,0x00000000,0x00004002,0x00000001,0x00000007,0x00000000,
    0x00000000,0x07000029,0x00100042,0x00000000,0x0010000a,0x00000000,0x00004001,0x00000002,
    0x070000a6,0x0011e012,0x00000001,0x0010002a,0x00000000,0x0010001a,0x00000000,0x070000ad,
    0x0011e000,0x0000003f,0x00004001,0x00000004,0x0010000a,0x00000000,0x0b00008c,0x00100012,
    0x00000000,0x00004001,0x00000001,0x00004001,0x00000001,0x0010100a,0x00000000,0x00004001,
    0x00000000,0x07000001,0x00100042,0x00000000,0x0010100a,0x00000000,0x00004001,0x00000002,
    0x05000056,0x00100032,0x00000000,0x00100086,0x00000000,0x0f000032,0x00102032,0x00000000,
    0x00100046,0x00000000,0x00004002,0x40000000,0xc0000000,0x00000000,0x00000000,0x00004002,
    0xbf800000,0x3f800000,0x00000000,0x00000000,0x08000036,0x001020c2,0x00000000,0x00004002,
    0x00000000,0x00000000,0x3f000000,0x3f800000,0x05000036,0x00102012,0x00000001,0x00004001,
    0x3f800000,0x0100003e,0x30494653,0x00000008,0x0000000c,0x00000000,
};
static const u32 r39_ps[] = {
    0x43425844,0x9e63bac1,0xf45519ab,0x6b92fbfc,0x4be5804e,0x00000001,0x0000011c,0x00000003,
    0x0000002c,0x00000084,0x000000b8,0x4e475349,0x00000050,0x00000002,0x00000008,0x00000038,
    0x00000000,0x00000001,0x00000003,0x00000000,0x0000000f,0x00000044,0x00000000,0x00000000,
    0x00000003,0x00000001,0x00000101,0x505f5653,0x7469736f,0x006e6f69,0x43584554,0x44524f4f,
    0xababab00,0x4e47534f,0x0000002c,0x00000001,0x00000008,0x00000020,0x00000000,0x00000000,
    0x00000003,0x00000000,0x0000000f,0x545f5653,0x65677261,0xabab0074,0x58454853,0x0000005c,
    0x00000050,0x00000017,0x0100086a,0x03001062,0x00101012,0x00000001,0x03000065,0x001020f2,
    0x00000000,0x05000036,0x00102012,0x00000000,0x0010100a,0x00000001,0x08000036,0x001020e2,
    0x00000000,0x00004002,0x00000000,0x00000000,0x3f800000,0x3f800000,0x0100003e,
};

// Require the linked compute replay implementation. Do not override Vulkan
// device features or submit writable vertex SPIR-V to a read-only device.
bool gfx_replay_supported(const Dev *d) __attribute__((weak));

static GShader *replay_shader11(Dev *dev, int stage, const void *blob, size_t n) {
    Dv device = { .d = dev };
    ShOpts opts;
    Shader s = {0};
    opts_for(&device, &opts);
    u32 hr = translate_stage11(&device, stage, blob, n, &opts, &s);
    GShader *result = NULL;
    if (!hr && (stage != SH_VS || (s.vs_uav_compute && s.replay_regs)))
        result = gshader_new(dev, &s);
    shader_free(&s);
    return result;
}

// One isolated draw through the real translator, compute, barriers and raster
// backend. Guard words catch cross-slot writes. The check covers this replay
// route and does not establish conformance for every SM5 shader.
static bool replay_draw11(Dev *d) {
    static const u32 initial[] = {17, 11, 12, 13, 19};
    static const u32 expected[] = {17, 7, 8, 9, 19, 17, 17, 12, 13, 19};
    static const u32 slots[] = {1,63};
    const GTexDesc rt = {1,1,1,1,1,1,2,VK_FORMAT_R8G8B8A8_UNORM,G_RT,G_DEFAULT};
    const VkViewport vp = {0,0,1,1,0,1};
    const VkRect2D rect = {{0,0},{1,1}};
    const GRaster rs = {.depth_clip=1};
    const GBlend blend = {.sample_mask=~0u, .rt={{.mask=15}}};
    const GDepth depth = {.cmp=VK_COMPARE_OP_ALWAYS};
    const VkClearColorValue black = { .float32={0,0,0,0} };
    bool ok = false;
    GCtx *g = gfx_new(d);
    if (!g) return false;
    GShader *vs = replay_shader11(d, SH_VS, r39_vs, sizeof r39_vs);
    GShader *ps = replay_shader11(d, SH_PS, r39_ps, sizeof r39_ps);
    GBuf *buffers[2] = {0}, *readback = gbuf_new(d,sizeof expected,0,G_STAGING,NULL);
    GView *uavs[2] = {0};
    GTex *target = gtex_new(d,&rt,NULL);
    GView *view = target ? gview_new(d,&(GViewDesc){.tex=target,.type=VK_IMAGE_VIEW_TYPE_2D,
        .fmt=rt.fmt,.mips=1,.layers=1},G_RT) : NULL;
    const char *step = "allocate";
    if (!vs || !ps || !readback || !view) goto done;
    for (int i=0; i<2; ++i) {
        buffers[i] = gbuf_new(d,sizeof initial,G_UAV,G_DEFAULT,initial);
        if (!buffers[i]) goto done;
        uavs[i] = gview_new(d,&(GViewDesc){.buf=buffers[i],.size=sizeof initial},G_UAV);
        if (!uavs[i]) goto done;
        gfx_uav(g,SH_VS,slots[i],uavs[i]);
    }
    gfx_shader(g,SH_VS,vs);
    gfx_shader(g,SH_PS,ps);
    gfx_targets(g,&view,1,NULL);
    gfx_topology(g,VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,0,false);
    gfx_viewports(g,&vp,1);
    gfx_scissors(g,&rect,1);
    gfx_raster(g,&rs);
    gfx_depth(g,&depth);
    gfx_blend(g,&blend);
    gfx_clear_color(g,view,&black,NULL,0);
    gfx_draw(g,3,1,0,0);
    for (int i=0; i<2; ++i) gfx_copy_buf(g,readback,i*sizeof initial,buffers[i],0,sizeof initial);
    void *data = NULL;
    step = "uav";
    if (!gfx_map_buf(g,readback,0,false,&data)) goto done;
    bool uav_ok = data && !memcmp(data,expected,sizeof expected);
    gfx_unmap_buf(g,readback);
    if (!uav_ok) goto done;
    u32 row = 0, slice = 0;
    step = "raster";
    if (!gfx_map_tex(g,target,0,0,0,false,&data,&row,&slice)) goto done;
    ok = data && row >= 4 && !memcmp(data, (const u8[]){255,0,255,255}, 4);
    gfx_unmap_tex(g,target,0,0);
done:
    if (getenv("VIGIL_HISTORY")) fprintf(stderr,"[R39REPLAY] stage=%s pass=%u\n",step,(u32)ok);
    gfx_free(g);
    for (int i=0; i<2; ++i) {
        gview_free(uavs[i]);
        gbuf_free(buffers[i]);
    }
    gview_free(view);
    gtex_free(target);
    gbuf_free(readback);
    gshader_free(vs);
    gshader_free(ps);
    return ok;
}

static bool replay_ready11(Dev *d, bool probe) {
    const char *enable = getenv("VIGIL_D3D11_REPLAY");
    if (!d->h || (enable && !strcmp(enable,"0")) || !gfx_replay_supported || !gfx_replay_supported(d))
        return false;
    // dev_get() owns one shared Vulkan device for the lifetime of the process.
    // Publish only a completed success to lower-level callers. Explicit 11.1
    // callers serialize the draw and remember failures as well as successes.
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static VkDevice tested;
    static _Atomic(VkDevice) passed;
    if (!probe) return atomic_load(&passed) == d->h;
    pthread_mutex_lock(&lock);
    if (tested != d->h) {
        atomic_store(&passed, replay_draw11(d) ? d->h : VK_NULL_HANDLE);
        tested = d->h;
    }
    bool ok = atomic_load(&passed) == d->h;
    pthread_mutex_unlock(&lock);
    return ok;
}
