// Giữ trạng thái cảnh trong GCtx. Các setter chỉ sửa St cho lần push kế tiếp.
static GShader *scene_post11(Cx *x, Sha *ps, SceneImage back) {
    if (!ps->blob) return NULL;
    u8 *copy = malloc(ps->size);
    if (!copy) return NULL;
    memcpy(copy,ps->blob,ps->size);
    u32 bytes = 0, sources = 0;
    const u8 *chunk = dxbc_chunk(copy,ps->size,"SHEX",&bytes);
    SceneImage logical = {0};
    GShader *result = NULL;
    if (chunk && !((uintptr_t)chunk & 3) && !(bytes & 3) &&
        scene_patch_post((u32 *)chunk,bytes/4,image_level[IMAGE_OPTICS],image_level[IMAGE_TILE],
                         &logical,&sources) && sources == 1 && logical.w == back.w && logical.h == back.h) {
        Shader shader = {0};
        ShOpts opts;
        opts_for(x->o.dev,&opts);
        if (translate(copy,ps->size,&opts,&shader)) result = gshader_new(x->o.dev->d,&shader);
        shader_free(&shader);
    }
    free(copy);
    return result;
}

static void scene_flush11(Cx *x, bool hud) {
    ScenePending11 *p = &x->pending;
    if (!p->draws) return;
    SceneHistory *h = x->scene;
    GCtx *g = x->g;
    bool small = false;
    if (hud && p->out && !h->frame.error && h->frame.n == p->plan.hud+1) {
        SceneImage back = h->frame.draws[p->plan.hud].color;
        int mode = image_level[IMAGE_OPTICS];
        if (back.generation == p->back && scene_enabled() &&
            scene_matches(h,back,screen_w,screen_h,mode,image_level[IMAGE_TILE])) {
            GShader *ps = scene_post11(x,p->ps,back);
            if (ps) {
                small = gfx_scene11(g,p->draws,p->out->v,p->source->v,p->vs->s,ps,p->plan.w,p->plan.h,mode);
                gshader_free(ps);
            }
            if (small) {
                h->filtered = p->back;
                if (h->samples < 9 || h->summary.frames == 299)
                    fprintf(stderr,"tachcanh D11 physical=%ux%u depth=%ux%u post=%d hud=%d\n",
                            p->plan.w,p->plan.h,p->plan.w,p->plan.h,p->plan.post,p->plan.hud);
            }
        }
    }
    if (!small) {
        h->fallback = hud ? "D11 thay đổi mẫu, thiếu clear hoặc không tạo được ảnh" : "D11 lệnh xen giữa cảnh";
        for (unsigned i = 0; i < p->draws; i++) gfx_draw(g,3,1,0,0);
        if (p->out) {
            gfx_targets(g,&p->out->v,1,NULL);
            gfx_shader(g,SH_VS,p->vs->s); gfx_shader(g,SH_PS,p->ps->s);
            gfx_srv(g,SH_PS,0,p->source->v);
            gfx_draw(g,3,1,0,0);
        }
    }
    ob_drop(p->vs); ob_drop(p->ps); ob_drop(p->source); ob_drop(p->out);
    p->vs = p->ps = NULL; p->source = p->out = NULL; p->draws = 0;
    cx_dirty_all(x);
}

static bool scene_simple11(Cx *x, const SceneDraw *d) {
    St *s = &x->s;
    if (d->vertices != 3 || d->first_vertex || d->topology != 4 || !d->pipeline || !d->pixel_shader ||
        s->nrtv != 1 || !s->rtv[0] || !s->rs || s->rs->r.wire || !s->rs->r.scissor ||
        s->nvp != 1 || s->nsc != 1 || s->sc[0][0] || s->sc[0][1] ||
        d->clip_w != d->color.w || d->clip_h != d->color.h ||
        s->vp[0].minDepth != 0 || s->vp[0].maxDepth != 1 ||
        s->il || s->bs || s->ds || s->mask != ~0u || s->pred || s->sh[SH_HS] ||
        s->sh[SH_DS] || s->sh[SH_GS] || s->sh[SH_PS]->uav || s->sh[SH_VS]->uav ||
        s->sh[SH_PS]->count || s->sh[SH_PS]->dual || s->rtv[0]->res->misc) return false;
    for (int k = 0; k < 4; k++) if (s->so[k]) return false;
    for (int k = 0; k < VBS; k++) if (s->vb[k].b) return false;
    for (int stage = 0; stage < SH_CS; stage++) {
        for (int k = 0; k < CBS; k++) if (s->cb[stage][k].b) return false;
        for (int k = 0; k < SAMPS; k++) if (s->samp[stage][k]) return false;
    }
    return true;
}

static bool scene_delay11(Cx *x) {
    ScenePending11 *p = &x->pending;
    SceneLog *log = &x->scene->frame;
    int i = log->n-1;
    if (log->error || i < 0 || !p->plan.w) return false;
    if (p->out) { scene_flush11(x,i == p->plan.hud); return false; }
    if (i < p->plan.first || i > p->plan.post) return false;
    SceneDraw *d = &log->draws[i];
    St *s = &x->s;
    if (!scene_simple11(x,d)) return false;
    if (i < p->plan.post) {
        if (d->flags != (SC_FULL|SC_PERSPECTIVE) || d->count || d->shader ||
            !s->dsv || s->dsv->rd || s->dsv->res->misc || !d->depth.generation ||
            i != p->plan.first+(int)p->draws) return false;
        if (!p->draws) {
            if (!ready(x)) return false;
        } else if (x->dirty || (x->dsh & 0x1f) || x->dvb ||
                   d->color.generation != log->draws[p->plan.first].color.generation ||
                   d->depth.generation != log->draws[p->plan.first].depth.generation) return false;
        p->draws++;
        return true;
    }
    if (!p->draws || d->color.generation != p->back || d->flags != (SC_FULL|SC_FLAT) ||
        d->shader != (SC_DIMENSIONS|SC_LOAD) || d->count != 1 || !s->srv[SH_PS][0] ||
        s->dsv || (x->dirty & ~(D_RT|D_VP|D_SC)) ||
        d->input[0].generation != log->draws[p->plan.first].color.generation ||
        d->color.w != d->input[0].w || d->color.h != d->input[0].h) return false;
    p->vs = s->sh[SH_VS]; p->ps = s->sh[SH_PS];
    p->out = s->rtv[0]; p->source = s->srv[SH_PS][0];
    ob_hold(p->vs); ob_hold(p->ps); ob_hold(p->out); ob_hold(p->source);
    return true;
}
