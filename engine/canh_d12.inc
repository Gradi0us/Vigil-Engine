// Chỉ dùng bản ghi nhỏ sau khi đối chiếu lại cả đồ thị lúc nộp.
// Mọi ảnh ở GENERAL. Rào rộng để cả clear và lần đọc ngoài danh sách đều thấy ảnh logic.
static void scene_sync12(List *l) {
    outside(l);
    mem_barrier(l,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,VK_ACCESS_2_MEMORY_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

static bool scene_blit_ok12(Dev *v, VkFormat fmt) {
    VkFormatProperties2 props = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 };
    v->vkGetPhysicalDeviceFormatProperties2(v->phys,fmt,&props);
    VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    return (props.formatProperties.optimalTilingFeatures & need) == need;
}

static void scene_restore12(List *l, Res *small, Res *full) {
    VKL;
    VkImageSubresourceLayers sub = {full->aspect,0,0,1};
    VkImageBlit2 region = { .sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2,
        .srcSubresource = sub, .dstSubresource = sub,
        .srcOffsets = {{0,0,0},{small->d.w,small->d.h,1}},
        .dstOffsets = {{0,0,0},{full->d.w,full->d.h,1}} };
    VkBlitImageInfo2 b = { .sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2,
        .srcImage = small->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL,
        .dstImage = full->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL,
        .regionCount = 1, .pRegions = &region, .filter = VK_FILTER_NEAREST };
    v->vkCmdBlitImage2(l->cb,&b);
}

static bool scene_small12(Device *dev, Res *r, ScenePlan p, Res **out) {
    ResDesc desc = r->d;
    desc.w = p.w; desc.h = p.h;
    return !res_new(dev,&desc,&r->hp,0,NULL,0,out);
}

static bool scene_replay12(List *l, SceneList *s, ScenePlan p, SceneGpu *g) {
    VKL;
    SceneState *world = &s->state[p.first], *effect = &s->state[p.post];
    Desc color = target_desc(g->color,0,0,NULL,false,0);
    Desc depth = target_desc(g->depth,0,0,NULL,true,0);
    Desc post = target_desc(g->post,0,0,NULL,false,0);
    if (!color.h || !depth.h || !post.h) return false;
    u32 extra = s->log.draws[p.first].n_extra;
    Desc targets[1+SCENE_EXTRA] = {color};
    for (u32 k = 0; k < extra; k++) {
        targets[k+1] = target_desc(g->extra[k],0,0,NULL,false,0);
        if (!targets[k+1].h) return false;
    }
    SceneImage full = s->log.draws[p.hud].color, small = {.w=p.w,.h=p.h};
    int clear = 0;
    scene_sync12(l);
    for (int i = 0; i < s->log.n; i++) {
        SceneState *t = &s->state[i];
        if (i == p.hud) {
            scene_sync12(l);
            scene_restore12(l,g->color,world->rt.res);
            scene_restore12(l,g->depth,world->ds.res);
            for (u32 j = 0; j < extra; j++) scene_restore12(l,g->extra[j],world->extra[j].res);
            scene_filter_draw(g->filter,l->cb,g->post->img,s->mode);
            scene_sync12(l);
        }
        if (i && i != p.hud && (i <= p.first || i >= p.post)) scene_sync12(l);
        if (i == p.post && s->copy_src) {
            SceneRect a = s->from, b = s->to;
            if (!scene_transfer(&a,&b,full,small,false,1,1)) return false;
            copy_img(l,g->post,0,(VkOffset3D){b.left,b.top,0},g->color,0,
                     (VkOffset3D){a.left,a.top,0},(VkExtent3D){a.right-a.left,a.bottom-a.top,1});
            scene_sync12(l);
        }
        while (clear < s->clears && s->clear[clear].before == i) {
            int k = clear++;
            Pend a = s->clear[k].p;
            u32 n = s->clear[k].n;
            Rect rect[8];
            bool scaled = a.d.res == world->rt.res || a.d.res == world->ds.res;
            for (u32 j = 0; j < extra; j++) if (a.d.res == world->extra[j].res) {
                a.d = targets[j+1]; scaled = true; break;
            }
            if (a.d.res == world->rt.res) a.d = color;
            if (a.d.res == world->ds.res) a.d = depth;
            for (u32 j = 0; j < n; j++) {
                Rect r = s->clear[k].rect[j];
                SceneRect box = scene_rect((SceneRect){r.l,r.t,r.r,r.b},full,small);
                rect[j] = scaled ? (Rect){box.left,box.top,box.right,box.bottom} : r;
            }
            clear_target(l,&a.d,a.v,a.aspect,n,n ? rect : NULL);
        }
        if (t->pso->compute) {
            u32 x = t->args[0], y = t->args[1];
            if (!scene_groups(&x,&y,full,small,t->pso->tx,t->pso->ty,true,false)) return false;
            l->pso = t->pso; l->root[1] = t->root;
            l->heap[0] = g->heap; l->heap[1] = NULL;
            l->set_dirty[1] = true; l->push_owner = -1;
            memset(l->push[1],0,sizeof l->push[1]);
            if (!prep_dispatch(l)) return false;
            v->vkCmdDispatch(l->cb,x,y,1);
            continue;
        }
        Desc rt = t->rt, ds = t->ds;
        l->vp[0] = t->vp; l->sc[0] = t->sc; l->nvp = l->nsc = 1;
        l->heap[0] = t->heap[0]; l->heap[1] = t->heap[1];
        memcpy(l->push[0],t->push,sizeof t->push);
        if (i >= p.first && i <= p.post) {
            SceneViewport vp = {t->vp.x,t->vp.y,t->vp.width,t->vp.height,t->vp.minDepth,t->vp.maxDepth};
            if (!scene_viewport(&vp,full,small)) return false;
            l->vp[0] = (VkViewport){vp.x,vp.y,vp.width,vp.height,vp.near_z,vp.far_z};
            int x = t->sc.offset.x, y = t->sc.offset.y;
            SceneRect box = scene_rect((SceneRect){x,y,x+(int)t->sc.extent.width,y+(int)t->sc.extent.height},full,small);
            l->sc[0] = (VkRect2D){{box.left,box.top},{box.right-box.left,box.bottom-box.top}};
            if (i == p.post) {
                rt = post;
                // GetDimensions và Load cùng dùng lưới vật lý của SV_Position.
                l->heap[0] = g->heap;
                l->push[0][effect->root->d.p[0].push/4] = 0;
            } else ds = depth;
        }
        if (i >= p.first && i < p.post) set_targets(l,1+extra,targets,ds);
        else set_targets(l,t->rt.h ? 1 : 0,&rt,ds);
        l->pso = i == p.post ? t->pso->small : t->pso; l->root[0] = t->root; l->topo = t->topo;
        l->sref = t->sref; l->zmin = t->zmin; l->zmax = t->zmax;
        memcpy(l->blend,t->blend,sizeof t->blend);
        l->bound[0] = NULL; l->push_owner = -1;
        l->dyn_dirty = l->set_dirty[0] = true;
        memcpy(l->vb,t->vb,sizeof t->vb);
        l->vb_lo = 0; l->vb_hi = 32;
        l->ib = t->ib; l->ib_type = t->ib_type; l->ib_dirty = true;
        if (!prep_draw(l,t->indexed)) return false;
        if (t->indexed) v->vkCmdDrawIndexed(l->cb,t->args[0],t->args[1],t->args[2],(i32)t->args[3],t->args[4]);
        else v->vkCmdDraw(l->cb,t->args[0],t->args[1],t->args[2],t->args[3]);
    }
    scene_sync12(l);
    if (s->readback) {
        // Giữ offset và pitch của ảnh logic sau HUD.
        VkCopyImageToBufferInfo2 copy = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2,
            .srcImage = s->readback->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL,
            .dstBuffer = s->destination, .regionCount = 1, .pRegions = &s->region };
        v->vkCmdCopyImageToBuffer2(l->cb,&copy);
        scene_sync12(l);
    }
    return !l->bad && clear == s->clears;
}

static void scene_record12(List *l) {
    SceneList *s = l->scene;
    Device *dev = l->o.dev;
    VKL;
    if (s->fallback || s->log.error || !s->log.n || l->front || l->hole || !scene_enabled()) return;
    Res *back = s->state[s->log.n-1].rt.res;
    if (!back) return;
    if (s->readback && (s->after != s->log.n || s->readback != back)) {
        s->fallback = "đọc lại ngoài HUD"; return;
    }
    LOCK(dev->mu);
    ScenePlan p = back->approved;
    int offset = back->approved_draws - s->log.n;
    UNLOCK(dev->mu);
    s->mode = image_level[IMAGE_OPTICS];
    int ratio = image_level[IMAGE_TILE];
    if (p.w && (offset < 0 || offset > p.first)) {
        s->fallback = "chuỗi cảnh trải qua nhiều danh sách"; return;
    }
    p.first -= offset; p.post -= offset; p.hud -= offset;
    if (!p.w || p.hud >= s->log.n || p.first < 0 || p.post <= p.first ||
        p.w != (u32)optics_size(back->d.w,s->mode,ratio) ||
        p.h != (u32)optics_size(back->d.h,s->mode,ratio)) return;
    s->post = p.post;
    SceneState *w = &s->state[p.first], *e = &s->state[p.post];
    Res *c = w->rt.res, *z = w->ds.res;
    if (s->copy_src && (s->copy_before != p.post || s->copy_src != c || s->copy_dst != back)) {
        s->fallback = "copy không cùng cặp ảnh"; return;
    }
    s->fallback = "không suy được nghịch đảo cỡ hậu kỳ";
    bool compute = e->pso->compute;
    if (compute != (s->uav != NULL)) return;
    if (!compute && (!e->pso->small || e->pso->scene_ratio != (u32)ratio ||
        e->pso->logical.w != back->d.w || e->pso->logical.h != back->d.h)) return;
    Desc output = s->state[p.hud].rt;
    if (compute) {
        s->fallback = "UAV không phải ảnh trình";
        if (!(back->d.flags & 4) || !e->pso->tx) return;
        s->expected_uav = uav_desc(dev,back,NULL,NULL).h;
        if (!s->expected_uav) return;
    }
    u32 sources = e->pso->sources;
    s->fallback = "đích hoặc bảng hậu kỳ không khớp";
    if (!c || !z || c == back || output.res != back || e->ds.h || e->root->d.np != 1 ||
        e->root->d.nr != (compute ? 2u : 1u) || e->root->d.p[0].type || e->root->d.p[0].push >= 256 ||
        e->root->d.r[0].off || e->root->d.r[0].base || e->root->d.r[0].space ||
        e->root->d.r[0].n != sources || e->root->d.r[0].type ||
        !sources || sources > 1+s->log.draws[p.first].n_extra ||
        s->log.draws[p.post].count != sources || output.fmt != (u32)back->fmt ||
        c->d.w != back->d.w || c->d.h != back->d.h || z->d.w != back->d.w || z->d.h != back->d.h ||
        w->rt.fmt != (u32)c->fmt || w->ds.ro || z->aspect != VK_IMAGE_ASPECT_DEPTH_BIT ||
        (c->d.flags & 8) || (back->d.flags & 8)) return;
    u32 extra = s->log.draws[p.first].n_extra, cleared = 0;
    for (u32 k = 0; k < extra; k++) {
        Res *r = w->extra[k].res;
        if (!r || !w->extra[k].h || w->extra[k].fmt != (u32)r->fmt ||
            r->d.w != back->d.w || r->d.h != back->d.h || !scene_blit_ok12(v,r->fmt)) return;
    }
    for (int i = 0; i < s->log.n; i++) {
        SceneState *t = &s->state[i];
        bool scene = i >= p.first && i < p.post;
        if (s->log.draws[i].flags & SC_UNSAFE || s->log.draws[i].n_extra != (scene ? extra : 0)) return;
        if (scene) for (u32 k = 0; k < extra; k++) if (t->extra[k].h != w->extra[k].h) return;
        if (i < p.first && (t->rt.res == c || t->ds.res == z || t->rt.res == back)) return;
        if (i >= p.first && i < p.post && (t->rt.h != w->rt.h || t->ds.h != w->ds.h ||
            !t->pso->writes_depth || !t->pso->solid || !t->pso->opaque)) return;
        if (i == p.post && compute) continue;
        if (i >= p.post && (t->rt.h != output.h || t->ds.h)) return;
        if (i == p.post && (t->indexed || !t->pso->opaque || t->sc.offset.x || t->sc.offset.y || t->sc.extent.width != back->d.w ||
            t->sc.extent.height != back->d.h || t->args[0] != 3 || t->args[1] != 1 ||
            t->args[2] || t->args[3] || t->topo != 4 || !t->pso->solid)) return;
    }
    bool cz = false, cc = false;
    s->fallback = "thiếu clear màu hoặc depth đầu cảnh";
    for (int i = 0; i < s->clears; i++) {
        Desc a = s->clear[i].p.d;
        if (a.res == back || s->clear[i].before > p.first) return;
        for (u32 k = 0; k < extra; k++) if (a.res == w->extra[k].res) {
            if (a.h != w->extra[k].h) return;
            if (!s->clear[i].n) cleared |= 1u << k;
        }
        if (a.res == c) { if (a.h != w->rt.h) return; cc |= !s->clear[i].n; }
        if (a.res == z) { if (a.h != w->ds.h) return; cz |= !s->clear[i].n; }
    }
    if (!cc || !cz || cleared != (1u << extra)-1) return;
    s->fallback = "không phục hồi được màu hoặc depth";
    if (!scene_blit_ok12(v,c->fmt) || !scene_blit_ok12(v,z->fmt)) return;
    for (u32 j = 0; j < sources; j++) {
        Res *src = j ? w->extra[j-1].res : c;
        if (src->d.flags & 8) return;
        s->expected[j] = srv_desc(dev,src,NULL).h;
        if (!s->expected[j]) return;
    }
    s->fallback = "thiếu ảnh, descriptor hoặc bộ lọc";
    // Không để allocator không Reset giữ không giới hạn các bộ ảnh.
    int held = 0;
    for (SceneGpu *it = l->al->scene; it; it = it->next) if (++held >= 4) {
        s->fallback = "allocator chưa Reset"; return;
    }
    SceneGpu *g = calloc(1,sizeof *g);
    if (!g) return;
    g->next = l->al->scene; l->al->scene = g;
    if (!scene_small12(dev,c,p,&g->color) || !scene_small12(dev,z,p,&g->depth) ||
        !scene_small12(dev,back,p,&g->post) ||
        heap_create12(dev,&(DHeapDesc){.n=sources+compute,.flags=1},&g->heap)) return;
    for (u32 k = 0; k < extra; k++) if (!scene_small12(dev,w->extra[k].res,p,&g->extra[k])) return;
    for (u32 j = 0; j < sources; j++) {
        Desc srv = srv_desc(dev,j ? g->extra[j-1] : g->color,NULL);
        if (!srv.h) return;
        desc_put((u64)&g->heap->at[j],&srv);
    }
    if (compute) {
        Desc uav = uav_desc(dev,g->post,NULL,NULL);
        if (!uav.h) return;
        desc_put((u64)&g->heap->at[1],&uav);
    }
    g->filter = scene_filter_new(v,g->post->img,back->img,back->fmt,back->d.w,back->d.h,s->mode);
    if (!g->filter) return;
    s->fallback = "ghi biến thể thất bại";
    List *tmp = calloc(1,sizeof *tmp);
    if (!tmp) return;
    VkCommandBuffer main = l->cb;
    bool ok = cb_next(l);
    tmp->cb = l->cb; l->cb = main;
    if (ok) {
        tmp->o.dev = dev; tmp->al = l->al;
        list_state(tmp,NULL);
        ok = scene_replay12(tmp,s,p,g);
        outside(tmp);
        if (!v->vkEndCommandBuffer(tmp->cb) && ok) {
            s->variant = tmp->cb;
            s->width = g->color->d.w; s->height = g->color->d.h;
            s->depth_w = g->depth->d.w; s->depth_h = g->depth->d.h;
            s->fallback = NULL;
        }
    }
    free(tmp);
}
