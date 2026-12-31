// Compile tests/vs_uav.hlsl with fxc /T vs_5_0 /E main /Fo vs.bin.
// Link like gfx_thu with d3d_sm5.c, d3d_dxil.c, d3d_spvopt.c and without gfx_soat/wrap.
#include "../d3d.h"
#include <unistd.h>
char vg_root[1024];
bool trace_api;
__thread Thread *self;
void log_api(const char *f, ...) { (void)f; }
bool gfx_lean(const Dev *d);
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed %s\n", #x); return 1; } } while (0)
int main(int argc, char **argv) {
    CHECK(argc == 2);
    unsigned char blob[8192];
    FILE *f = fopen(argv[1],"rb");
    CHECK(f);
    size_t n = fread(blob,1,sizeof blob,f);
    fclose(f);
    snprintf(vg_root,sizeof vg_root,"/tmp");
    Dev *d = dev_get();
    if (!d) return 77;
    GCtx *g = gfx_new(d);
    CHECK(g);
    ShOpts o = {0};
    gfx_opts(d,&o);
    o.spec[2] = gfx_lean(d);
    Shader s = {0};
    CHECK(shader_dxbc(blob,n,&o,&s) && s.stage == SH_VS && !s.vs_uav_compute);
    shader_free(&s);
    o.vs_uav_compute = true;
    if (!shader_dxbc(blob,n,&o,&s)) { fprintf(stderr,"%s\n",s.err); return 1; }
    CHECK(s.stage == SH_VS && s.vs_uav_compute);
    GShader *vs = gshader_new(d,&s);
    shader_free(&s);
    CHECK(vs);
    u32 init[16];
    memset(init,0xff,sizeof init);
    GBuf *b = gbuf_new(d,sizeof init,G_UAV,G_DEFAULT,init);
    GBuf *rb = gbuf_new(d,sizeof init,0,G_STAGING,NULL);
    CHECK(b && rb);
    GView *v = gview_new(d,&(GViewDesc){.buf=b,.size=sizeof init},G_UAV);
    CHECK(v);
    gfx_topology(g,VK_PRIMITIVE_TOPOLOGY_POINT_LIST,0,false);
    gfx_shader(g,SH_VS,vs);
    gfx_uav(g,SH_VS,3,v);
    // Exercise both index sizes, first index, nonzero indirect offset and guard words.
    const u16 i16[]={99,2,1,3};
    const u32 i32[]={98,1,3,2};
    for(int it=0;it<4;it++){
        GBuf *ib=gbuf_new(d,(it&1)?sizeof i32:sizeof i16,G_INDEX,G_DEFAULT,(it&1)?(const void*)i32:(const void*)i16);
        CHECK(ib);
        gfx_ibuf(g,ib,0,(it&1)?VK_INDEX_TYPE_UINT32:VK_INDEX_TYPE_UINT16);
        if(it<2)gfx_draw_indexed(g,3,3,1,0,0);
        else {
            u32 args[]={123,3,3,1,0,0};
            GBuf *ab=gbuf_new(d,sizeof args,G_INDIRECT,G_DEFAULT,args);
            CHECK(ab);
            gfx_draw_indirect(g,ab,4,true);
            gbuf_free(ab);
        }
        gfx_copy_buf(g,rb,0,b,0,sizeof init);
        u32 *x;
        CHECK(gfx_map_buf(g,rb,0,false,(void**)&x));
        for (u32 i=0;i<16;i++) CHECK(x[i] == ((i<12 && i%4) ? i%4+10*(i/4) : ~0u));
        gfx_unmap_buf(g,rb);
        gbuf_free(ib);
        gfx_update_buf(g,b,0,sizeof init,init);
    }
    u32 zero[16]={0};
    gfx_update_buf(g,b,0,sizeof zero,zero);
    u32 bads[][6]={{0,0,1,0,0,0},{0,3,0,0,0,0},{0,65536,1,0,0,0},{0,3,1,3,0,0}};
    for(int it=0;it<4;it++) {
        GBuf *ab=gbuf_new(d,sizeof bads[0],G_INDIRECT,G_DEFAULT,bads[it]);
        CHECK(ab);
        gfx_draw_indirect(g,ab,4,it==3);
        gbuf_free(ab);
    }
    gfx_copy_buf(g,rb,0,b,0,sizeof init);
    u32 *z;
    CHECK(gfx_map_buf(g,rb,0,false,(void**)&z));
    for (u32 i=0;i<16;i++) CHECK(z[i]==0);
    gfx_unmap_buf(g,rb);
    gfx_update_buf(g,b,0,sizeof init,init);
    u32 cmd[]={37,4,3,7,9};
    GBuf *arg=gbuf_new(d,sizeof cmd,G_INDIRECT,G_DEFAULT,cmd);
    CHECK(arg);
    gfx_draw_indirect(g,arg,4,false);
    gbuf_free(arg);
    gfx_copy_buf(g,rb,0,b,0,sizeof init);
    u32 *p;
    CHECK(gfx_map_buf(g,rb,0,false,(void**)&p));
    for (u32 i=0;i<16;i++) CHECK(p[i] == (i<12 ? i%4+10*(i/4) : ~0u));
    gfx_unmap_buf(g,rb);
    gfx_update_buf(g,b,0,sizeof init,init);
    gfx_draw(g,4,3,7,9);
    gfx_copy_buf(g,rb,0,b,0,sizeof init);
    CHECK(gfx_map_buf(g,rb,0,false,(void**)&p));
    for (u32 i=0;i<16;i++) CHECK(p[i] == (i<12 ? i%4+10*(i/4) : ~0u));
    gfx_unmap_buf(g,rb);
    gview_free(v); gbuf_free(rb); gbuf_free(b); gshader_free(vs); gfx_free(g);
    puts("VS UAV direct, indexed, indirect and dispatch guards passed");
    return 0;
}
