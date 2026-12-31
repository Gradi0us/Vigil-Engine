// Link like vs_uav.c with -I pointing to the tools/ref671.cmd output.
#if defined(VIGIL_TEST_MULTI)
#include <shader_multi.h>
#define REPLAY_WORDS 4
#elif defined(VIGIL_TEST_ATTRIBUTE)
#include <shader_attr.h>
#define REPLAY_WORDS 2
#else
#include <shader671.h>
#define REPLAY_WORDS 1
#endif
#include "../d3d.h"
#include <unistd.h>
char vg_root[1024];
bool trace_api, wow_on;
void clip_install(Dev *d) { (void)d; }
void frame_wait_gpu(u64 ns) { (void)ns; }
void frame_gpu_busy(u64 ns) { (void)ns; }
void frame_submit(void) {}
void frame_gpu_name(const char *s) { (void)s; }
__thread Thread *self;
void log_api(const char *f, ...) { (void)f; }
bool gfx_lean(const Dev *d);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed %s\n", #x); return 1; } } while (0)
int main(void) {
    snprintf(vg_root,sizeof vg_root,"/tmp");
    Dev *d = dev_get();
    if (!d) return 77;
    GCtx *g = gfx_new(d);
    CHECK(g);
    ShOpts o = {0};
    gfx_opts(d,&o);
    o.spec[2] = gfx_lean(d);
    Shader s = {0};
    o.vs_uav_compute = true;
    if (!shader_dxbc(writer,sizeof writer,&o,&s)) { fprintf(stderr,"%s\n",s.err); return 1; }
    CHECK(s.vs_uav_compute && s.out_n==REPLAY_WORDS);
    GShader *vs = gshader_new(d,&s);
    shader_free(&s);
    CHECK(vs && shader_dxbc(color,sizeof color,&o,&s));
    GShader *ps = gshader_new(d,&s);
    shader_free(&s);
    CHECK(ps);
    GTexDesc td={4,1,1,1,1,1,2,VK_FORMAT_R32_UINT,G_RT,G_DEFAULT};
    GTex *rt=gtex_new(d,&td,NULL);
    td.usage=G_STAGING;
    td.use=0;
    GTex *read=gtex_new(d,&td,NULL);
    CHECK(rt && read);
    GView *view=gview_new(d,&(GViewDesc){.tex=rt,.type=VK_IMAGE_VIEW_TYPE_2D,.fmt=td.fmt,.mips=1,.layers=1},G_RT);
    CHECK(view);
    gfx_targets(g,&view,1,NULL);
    gfx_viewports(g,&(VkViewport){0,0,4,1,0,1},1);
    gfx_raster(g,&(GRaster){.depth_clip=1});
    gfx_depth(g,&(GDepth){0});
    gfx_topology(g,VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,0,false);
    gfx_shader(g,SH_VS,vs);
    gfx_shader(g,SH_PS,ps);
    u32 ix[]={99,0,1,2}, zero[129*4]={0};
    GBuf *ib=gbuf_new(d,sizeof ix,G_INDEX,G_DEFAULT,ix);
    GBuf *b=gbuf_new(d,sizeof zero,G_UAV,G_DEFAULT,zero);
    GBuf *rb=gbuf_new(d,sizeof zero,0,G_STAGING,NULL);
    CHECK(ib && b && rb);
    gfx_ibuf(g,ib,0,VK_INDEX_TYPE_UINT32);
    GView *v=gview_new(d,&(GViewDesc){.buf=b,.size=sizeof zero},G_UAV);
    CHECK(v);
    gfx_uav(g,SH_VS,1,v);
    u32 words[] = {0,3,2,0,0,3,65,1,0,0,3,2,2,0,0,65535,65535,0,0};
    GBuf *args=gbuf_new(d,sizeof words,G_INDIRECT,G_DEFAULT,words);
    GBuf *gpu_args=gbuf_new(d,sizeof words,G_INDIRECT,G_DEFAULT,NULL);
    CHECK(args && gpu_args);
    const u32 counts[] = {1,2,65,129,1,2,65,0,0,1,2,1,2,65,0,0,1};
    for(unsigned k=0;k<sizeof counts/sizeof counts[0];k++){
        u32 count=counts[k]; fprintf(stderr,"replay case %u\n",k);
        gfx_update_buf(g,b,0,sizeof zero,zero);
        gfx_clear_color(g,view,&(VkClearColorValue){0},NULL,0);
        gfx_topology(g,k==9||k==10 ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,0,false);
        if((k>=5 && k<=8) || (k>=12 && k<=15)) {
            if(k==12) gfx_copy_buf(g,gpu_args,0,args,0,sizeof words);
            const u32 offsets[]={1,5,10,15};
            unsigned op=k-(k>=12?12:5);
            gfx_draw_indirect(g,k>=12?gpu_args:args,offsets[op]*4,op==1||op==2);
#ifdef VIGIL_TEST_REPLAY
            extern u64 test_replay_capacity(GCtx *);
            CHECK(test_replay_capacity(g)==(k>=12 ? 16u<<20 : 129*3*16*REPLAY_WORDS));
#endif
        } else if(k&1) gfx_draw_indexed(g,3,count,1,0,0);
        else gfx_draw(g,3,count,0,0);
        gfx_copy_tex(g,read,0,0,(VkOffset3D){0},rt,0,0,(VkOffset3D){0},(VkExtent3D){4,1,1});
        gfx_copy_buf(g,rb,0,b,0,sizeof zero);
        u32 *p,row,slice;
        CHECK(gfx_map_buf(g,rb,0,false,(void**)&p));
        for(u32 i=0;i<129*4;i++) CHECK(p[i]==(i<count*4&&i%4<3?0xa0000000u+i%4:0));
        gfx_unmap_buf(g,rb);
        CHECK(gfx_map_tex(g,read,0,0,0,false,(void**)&p,&row,&slice));
        for(int i=0;i<4;i++) CHECK(p[i]==(count?(REPLAY_WORDS==4?(u32)(27+i):REPLAY_WORDS==2?(u32)(7+i):0x5392c761u):0));
        gfx_unmap_tex(g,read,0,0);
    }
    gbuf_free(gpu_args); gbuf_free(args);
    gview_free(v); gview_free(view); gtex_free(rt); gtex_free(read);
    gbuf_free(rb); gbuf_free(b); gbuf_free(ib);
    gshader_free(vs); gshader_free(ps); gfx_free(g);
    puts("VS UAV raster replay passed");
    return 0;
}
