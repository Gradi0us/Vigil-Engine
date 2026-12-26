#define VG_PLAIN_MALLOC
#include "../nt_d3d11.c"
#include <assert.h>

// Chỉ gọi phần ghi đồ thị, không cần thiết bị Vulkan.
int main(void) {
    static SceneHistory h;
    static Cx x;
    static State raster, blend;
    static Sha vs, ps, flat, post, hud;
    static Res tex[4];
    static View view[4];
    x.scene = &h;
    for (int i = 0; i < 4; i++) {
        tex[i].generation = i+1;
        tex[i].o.kind = K_TEX2;
        tex[i].samples = tex[i].layers = tex[i].mips = 1;
        tex[i].w = i == 3 ? 16 : 1280;
        tex[i].h = i == 3 ? 16 : 720;
        view[i].res = &tex[i];
    }
    vs.serial = 5; vs.hints = SC_PERSPECTIVE;
    ps.serial = 6; flat.serial = 7; flat.hints = SC_FLAT;
    post.serial = 8; post.hints = SC_DIMENSIONS | SC_LOAD;
    hud.serial = 9; hud.hints = SC_LOAD;
    raster.r.scissor = true;
    blend.b.rt[0].on = true;
    St *s = &x.s;
    s->topo = 4; s->mask = ~0u; s->rs = &raster;
    s->nrtv = s->nvp = s->nsc = 1;
    s->vp[0] = (VkViewport){0,0,1280,720,0,1};
    x.hi_srv[SH_PS] = 1;
    SceneImage back = {3,0,0,1280,720};
    for (int i = 0; i < 5; i++) {
        s->sc[0][2] = 1280; s->sc[0][3] = 720;
        s->sh[SH_VS] = &vs; s->sh[SH_PS] = &ps;
        s->rtv[0] = view; s->dsv = view+1;
        s->srv[SH_PS][0] = NULL; s->bs = NULL;
        for (int j = 0; j < 4; j++) scene_draw11(&x,3,0,true);
        assert(scene_simple11(&x,h.frame.draws));
        s->sh[SH_VS] = &flat; s->sh[SH_PS] = &post;
        s->rtv[0] = view+2; s->dsv = NULL; s->srv[SH_PS][0] = view;
        scene_draw11(&x,3,0,true);
        assert(scene_simple11(&x,h.frame.draws+4));
        s->bs = &blend; s->sh[SH_PS] = &hud; s->srv[SH_PS][0] = view+3;
        s->sc[0][2] = s->sc[0][3] = 16;
        scene_draw11(&x,3,0,true);
        assert(scene_matches(&h,back,1072,482,4,67) == (i == 3));
        ScenePlan p = scene_select(&h,back,1072,482,4,67);
        assert((p.w == 858 && p.h == 482) == (i == 2 || i == 3));
        if (i == 3) post.serial++;
    }
    assert(h.counts.draws == 30 && h.counts.passes == 10);
    puts("OK D11 scene");
    return 0;
}
