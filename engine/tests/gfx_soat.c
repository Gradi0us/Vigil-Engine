// Bộ soát lệnh Vulkan nhỏ, chỉ dùng khi thử: lavapipe bỏ qua layout và rào chắn nên lỗi loại này không lộ ra hình.
// Dịch kèm tệp này thì d3d_gfx.c tự gọi gfx_soat(): mọi hàm vkCmd* liên quan bị bọc lại, lúc nộp lệnh thì đi lại từng sự kiện theo đúng thứ tự
// và kiểm: layout khai đúng với layout thật, ghi rồi đọc phải có rào chắn đúng tầng, không copy/rào chắn/compute trong pass, định dạng pipeline khớp với pass.
#define _GNU_SOURCE
#include "../d3d.h"
#include <stdarg.h>
#define YEU __attribute__((weak))
YEU void frame_present(void) {} YEU void frame_wait_gpu(u64 ns) { (void)ns; } YEU void frame_gpu_busy(u64 ns) { (void)ns; } YEU void frame_submit(void) {} YEU int frame_depth(int n) { return n; } YEU i64 frame_next_time(i64 now, i64 p) { (void)p; return now; } YEU void frame_gpu_name(const char *n) { (void)n; } YEU bool wow_on; // dieu_phoi.c, nt_wow.c không có mặt ở đây
static Dev real; static int errs; static pthread_mutex_t mu = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP; // luồng nền cũng dựng pipeline
static void bad(const char *f, ...) { if (++errs > 40) return; va_list a; va_start(a, f); fprintf(stderr, "SOÁT: "); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
int gfx_soat_errors(void) { return errs; }
typedef struct { u64 k; void *v; } Ent; typedef struct { Ent *e; u32 n, cap; } Map;
static void **slot(Map *m, u64 k) { // thêm nếu chưa có
    if (m->n * 2 >= m->cap) { Map t = { calloc(m->cap ? m->cap * 2 : 1024, sizeof(Ent)), 0, m->cap ? m->cap * 2 : 1024 }; for (u32 j = 0; j < m->cap; j++) if (m->e[j].k) *slot(&t, m->e[j].k) = m->e[j].v; free(m->e); *m = t; }
    u32 h = (u32)((k ^ k >> 17) * 0x9E3779B97F4A7C15ull >> 40); while (m->e[h % m->cap].k && m->e[h % m->cap].k != k) h++;
    Ent *e = &m->e[h % m->cap]; if (!e->k) { e->k = k; m->n++; } return &e->v;
}
static void *get(Map *m, u64 k) { pthread_mutex_lock(&mu); void *v = *slot(m, k); pthread_mutex_unlock(&mu); return v; }
static void put(Map *m, u64 k, void *v) { pthread_mutex_lock(&mu); *slot(m, k) = v; pthread_mutex_unlock(&mu); }
typedef struct { VkImageLayout lay; u64 ws, vis, rs; } Sub; typedef struct { u32 mips, layers; bool deep; VkFormat fmt; Sub *s; } Img;
typedef struct { VkImage img; u32 m, mips, l, layers; VkFormat fmt; } Vw;
typedef struct { int kind; VkImage img; u32 m, mips, l, layers; VkImageLayout a, b; u64 ss, ds; bool write; const char *what; } Ev; // kind 0 rào chắn ảnh, 1 rào chắn chung, 2 dùng
typedef struct { VkImageView v; VkImageLayout lay; bool uav; } Ds; typedef struct { Ds d[1024]; } Set;
typedef struct { VkFormat rt[8], z, s; u32 n; VkPipelineLayout lay; } Pi; typedef struct { u32 n; u64 dsl[4]; } Lay;
typedef struct { Ev *e; int n, cap; bool pass; Pi fm; Pi *pipe[2]; struct { Set *s; VkPipelineLayout lay; } set[2][4]; u32 draws; } Cb;
static Map imgs, views, sets, cbs, pipes, lays, dsls;
static Cb *cb_get(VkCommandBuffer c) { void **p = slot(&cbs, (u64)c); if (!*p) *p = calloc(1, sizeof(Cb)); return *p; }
static void ev(Cb *c, Ev e) { if (c->n == c->cap) c->e = realloc(c->e, (size_t)(c->cap = c->cap ? c->cap * 2 : 256) * sizeof e); c->e[c->n++] = e; }
static void use(Cb *c, VkImage i, u32 m, u32 mips, u32 l, u32 layers, VkImageLayout lay, u64 stage, bool w, const char *what) { ev(c, (Ev){ 2, i, m, mips, l, layers, lay, lay, 0, stage, w, what }); }
static void use_view(Cb *c, VkImageView v, VkImageLayout lay, u64 stage, bool w, const char *what) { Vw *x = *slot(&views, (u64)v); if (!x) { bad("%s: view lạ", what); return; } use(c, x->img, x->m, x->mips, x->l, x->layers, lay, stage, w, what); }
static void outside(Cb *c, const char *what) { if (c->pass) bad("%s nằm trong pass", what); }

static VkResult w_img(VkDevice d, const VkImageCreateInfo *i, const VkAllocationCallbacks *a, VkImage *o) { VkResult r = real.vkCreateImage(d, i, a, o); if (!r) { pthread_mutex_lock(&mu); Img *x = calloc(1, sizeof *x); x->mips = i->mipLevels; x->layers = i->arrayLayers; x->deep = i->imageType == VK_IMAGE_TYPE_3D; x->fmt = i->format; x->s = calloc((size_t)x->mips * x->layers, sizeof(Sub)); *slot(&imgs, (u64)*o) = x; pthread_mutex_unlock(&mu); } return r; }
static VkResult w_view(VkDevice d, const VkImageViewCreateInfo *i, const VkAllocationCallbacks *a, VkImageView *o) { VkResult r = real.vkCreateImageView(d, i, a, o); if (!r) { pthread_mutex_lock(&mu); Vw *x = calloc(1, sizeof *x); const VkImageSubresourceRange *s = &i->subresourceRange; *x = (Vw){ i->image, s->baseMipLevel, s->levelCount, s->baseArrayLayer, s->layerCount, i->format }; Img *m = *slot(&imgs, (u64)i->image); if (m && m->deep) x->l = 0, x->layers = 1; *slot(&views, (u64)*o) = x; pthread_mutex_unlock(&mu); } else bad("vkCreateImageView %d", r); return r; }
static VkResult w_pl(VkDevice d, const VkPipelineLayoutCreateInfo *i, const VkAllocationCallbacks *a, VkPipelineLayout *o) { VkResult r = real.vkCreatePipelineLayout(d, i, a, o); if (!r) { Lay *l = calloc(1, sizeof *l); l->n = i->setLayoutCount; for (u32 k = 0; k < l->n && k < 4; k++) l->dsl[k] = (u64)i->pSetLayouts[k]; put(&lays, (u64)*o, l); } return r; }
static VkResult w_dsl(VkDevice d, const VkDescriptorSetLayoutCreateInfo *i, const VkAllocationCallbacks *a, VkDescriptorSetLayout *o) { VkResult r = real.vkCreateDescriptorSetLayout(d, i, a, o); if (!r) put(&dsls, (u64)*o, (void *)(uintptr_t)i->bindingCount); return r; }
static VkResult w_gp(VkDevice d, VkPipelineCache c, u32 n, const VkGraphicsPipelineCreateInfo *i, const VkAllocationCallbacks *a, VkPipeline *o) { VkResult r = real.vkCreateGraphicsPipelines(d, c, n, i, a, o); if (!r) { const VkPipelineRenderingCreateInfo *q = i->pNext; Pi *p = calloc(1, sizeof *p); p->n = q->colorAttachmentCount; memcpy(p->rt, q->pColorAttachmentFormats, p->n * 4); p->z = q->depthAttachmentFormat; p->s = q->stencilAttachmentFormat; p->lay = i->layout; put(&pipes, (u64)*o, p); } return r; }
static VkResult w_cp(VkDevice d, VkPipelineCache c, u32 n, const VkComputePipelineCreateInfo *i, const VkAllocationCallbacks *a, VkPipeline *o) { VkResult r = real.vkCreateComputePipelines(d, c, n, i, a, o); if (!r) { Pi *p = calloc(1, sizeof *p); p->lay = i->layout; put(&pipes, (u64)*o, p); } return r; }
static VkResult w_alloc(VkDevice d, const VkDescriptorSetAllocateInfo *i, VkDescriptorSet *o) { VkResult r = real.vkAllocateDescriptorSets(d, i, o); if (!r) { void **p = slot(&sets, (u64)*o); if (*p) memset(*p, 0, sizeof(Set)); else *p = calloc(1, sizeof(Set)); } return r; }
static void w_upd(VkDevice d, u32 n, const VkWriteDescriptorSet *w, u32 m, const VkCopyDescriptorSet *c) {
    for (u32 k = 0; k < n; k++) if (w[k].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || w[k].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || w[k].descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) { Set *s = *slot(&sets, (u64)w[k].dstSet); if (w[k].dstBinding < 1024) s->d[w[k].dstBinding] = (Ds){ w[k].pImageInfo->imageView, w[k].pImageInfo->imageLayout, w[k].descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE }; }
    real.vkUpdateDescriptorSets(d, n, w, m, c);
}
static bool fits(VkPipelineLayout a, VkPipelineLayout b, u32 k) { Lay *x = get(&lays, (u64)a), *y = get(&lays, (u64)b); if (a == b) return true; if (!x || !y || k >= x->n || k >= y->n) return false; return !memcmp(x->dsl, y->dsl, (k + 1) * 8); } // hai layout giống nhau tới set k thì dùng chung được
static VkResult w_begin(VkCommandBuffer c, const VkCommandBufferBeginInfo *i) { Cb *x = cb_get(c); Ev *e = x->e; int cap = x->cap; memset(x, 0, sizeof *x); x->e = e; x->cap = cap; return real.vkBeginCommandBuffer(c, i); }
static VkResult w_end(VkCommandBuffer c) { outside(cb_get(c), "vkEndCommandBuffer"); return real.vkEndCommandBuffer(c); }
static void w_bar(VkCommandBuffer c, const VkDependencyInfo *i) {
    Cb *x = cb_get(c); outside(x, "rào chắn"); for (u32 k = 0; k < i->memoryBarrierCount; k++) ev(x, (Ev){ .kind = 1, .ss = i->pMemoryBarriers[k].srcStageMask, .ds = i->pMemoryBarriers[k].dstStageMask });
    for (u32 k = 0; k < i->imageMemoryBarrierCount; k++) { const VkImageMemoryBarrier2 *b = &i->pImageMemoryBarriers[k]; const VkImageSubresourceRange *r = &b->subresourceRange; ev(x, (Ev){ 0, b->image, r->baseMipLevel, r->levelCount, r->baseArrayLayer, r->layerCount, b->oldLayout, b->newLayout, b->srcStageMask, b->dstStageMask, false, "rào chắn" }); if (b->srcStageMask & VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT) bad("rào chắn ALL_COMMANDS"); }
    real.vkCmdPipelineBarrier2(c, i);
}
#define S_Z (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT)
static void w_render(VkCommandBuffer c, const VkRenderingInfo *i) {
    Cb *x = cb_get(c); outside(x, "vkCmdBeginRendering"); x->pass = true; memset(&x->fm, 0, sizeof x->fm); x->fm.n = i->colorAttachmentCount;
    for (u32 k = 0; k < i->colorAttachmentCount; k++) { const VkRenderingAttachmentInfo *a = &i->pColorAttachments[k]; if (!a->imageView) continue; use_view(x, a->imageView, a->imageLayout, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, true, "đích màu"); x->fm.rt[k] = ((Vw *)*slot(&views, (u64)a->imageView))->fmt; if (a->resolveImageView) use_view(x, a->resolveImageView, a->resolveImageLayout, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, true, "đích resolve"); }
    const VkRenderingAttachmentInfo *z = i->pDepthAttachment ? i->pDepthAttachment : i->pStencilAttachment; if (z && z->imageView) { use_view(x, z->imageView, z->imageLayout, S_Z, z->imageLayout != VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, "đích depth"); VkFormat f = ((Vw *)*slot(&views, (u64)z->imageView))->fmt; if (i->pDepthAttachment) x->fm.z = f; if (i->pStencilAttachment) x->fm.s = f; }
    real.vkCmdBeginRendering(c, i);
}
static void w_endr(VkCommandBuffer c) { Cb *x = cb_get(c); if (!x->pass) bad("vkCmdEndRendering khi không có pass"); x->pass = false; real.vkCmdEndRendering(c); }
static void w_bind(VkCommandBuffer c, VkPipelineBindPoint b, VkPipeline p) { cb_get(c)->pipe[b == VK_PIPELINE_BIND_POINT_COMPUTE] = get(&pipes, (u64)p); real.vkCmdBindPipeline(c, b, p); }
static void w_sets(VkCommandBuffer c, VkPipelineBindPoint b, VkPipelineLayout l, u32 f, u32 n, const VkDescriptorSet *s, u32 dn, const u32 *dy) { Cb *x = cb_get(c); for (u32 k = 0; k < n; k++) { x->set[b == VK_PIPELINE_BIND_POINT_COMPUTE][f + k].s = *slot(&sets, (u64)s[k]); x->set[b == VK_PIPELINE_BIND_POINT_COMPUTE][f + k].lay = l; } real.vkCmdBindDescriptorSets(c, b, l, f, n, s, dn, dy); }
static void work(VkCommandBuffer c, int cs) { // trước mỗi lệnh vẽ hay compute
    Cb *x = cb_get(c); Pi *p = x->pipe[cs]; if (!p) { bad("vẽ khi chưa gắn pipeline"); return; } if (cs) outside(x, "compute"); else if (!x->pass) bad("vẽ ngoài pass");
    if (!cs && (memcmp(p->rt, x->fm.rt, sizeof p->rt) || p->z != x->fm.z || p->s != x->fm.s || p->n != x->fm.n)) bad("định dạng pipeline khác với pass");
    Lay *l = get(&lays, (u64)p->lay); static const u64 st[] = { VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT, VK_PIPELINE_STAGE_2_TESSELLATION_EVALUATION_SHADER_BIT };
    for (u32 k = 0; k < l->n; k++) { if (!get(&dsls, l->dsl[k])) continue; Set *s = x->set[cs][k].s; if (!s || !fits(x->set[cs][k].lay, p->lay, k)) { bad("set %u chưa gắn đúng layout", k); continue; } for (int j = 0; j < 1024; j++) if (s->d[j].v) use_view(x, s->d[j].v, s->d[j].lay, cs ? VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT : st[k], s->d[j].uav, s->d[j].uav ? "UAV" : "SRV"); }
}
static void w_draw(VkCommandBuffer c, u32 a, u32 b, u32 e, u32 f) { work(c, 0); real.vkCmdDraw(c, a, b, e, f); }
static void w_drawi(VkCommandBuffer c, u32 a, u32 b, u32 e, i32 f, u32 g) { work(c, 0); real.vkCmdDrawIndexed(c, a, b, e, f, g); }
static void w_ind(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, u32 n, u32 s) { work(c, 0); real.vkCmdDrawIndirect(c, b, o, n, s); }
static void w_indi(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, u32 n, u32 s) { work(c, 0); real.vkCmdDrawIndexedIndirect(c, b, o, n, s); }
static void w_disp(VkCommandBuffer c, u32 a, u32 b, u32 e) { work(c, 1); real.vkCmdDispatch(c, a, b, e); }
static void w_dispi(VkCommandBuffer c, VkBuffer b, VkDeviceSize o) { work(c, 1); real.vkCmdDispatchIndirect(c, b, o); }
#define SUBR(s) (s).mipLevel, 1, (s).baseArrayLayer, (s).layerCount
static void w_cpb(VkCommandBuffer c, const VkCopyBufferInfo2 *i) { outside(cb_get(c), "copy buffer"); real.vkCmdCopyBuffer2(c, i); }
static void w_fill(VkCommandBuffer c, VkBuffer b, VkDeviceSize o, VkDeviceSize n, u32 v) { outside(cb_get(c), "fill buffer"); real.vkCmdFillBuffer(c, b, o, n, v); }
static void w_cpi(VkCommandBuffer c, const VkCopyImageInfo2 *i) { Cb *x = cb_get(c); outside(x, "copy"); for (u32 k = 0; k < i->regionCount; k++) { use(x, i->srcImage, SUBR(i->pRegions[k].srcSubresource), i->srcImageLayout, VK_PIPELINE_STAGE_2_COPY_BIT, false, "nguồn copy"); use(x, i->dstImage, SUBR(i->pRegions[k].dstSubresource), i->dstImageLayout, VK_PIPELINE_STAGE_2_COPY_BIT, true, "đích copy"); } real.vkCmdCopyImage2(c, i); }
static void w_res(VkCommandBuffer c, const VkResolveImageInfo2 *i) { Cb *x = cb_get(c); outside(x, "resolve"); use(x, i->srcImage, SUBR(i->pRegions[0].srcSubresource), i->srcImageLayout, VK_PIPELINE_STAGE_2_RESOLVE_BIT, false, "nguồn resolve"); use(x, i->dstImage, SUBR(i->pRegions[0].dstSubresource), i->dstImageLayout, VK_PIPELINE_STAGE_2_RESOLVE_BIT, true, "đích resolve"); real.vkCmdResolveImage2(c, i); }
static void w_blit(VkCommandBuffer c, const VkBlitImageInfo2 *i) { Cb *x = cb_get(c); outside(x, "blit"); use(x, i->srcImage, SUBR(i->pRegions[0].srcSubresource), i->srcImageLayout, VK_PIPELINE_STAGE_2_BLIT_BIT, false, "nguồn blit"); use(x, i->dstImage, SUBR(i->pRegions[0].dstSubresource), i->dstImageLayout, VK_PIPELINE_STAGE_2_BLIT_BIT, true, "đích blit"); real.vkCmdBlitImage2(c, i); }
static void w_b2i(VkCommandBuffer c, const VkCopyBufferToImageInfo2 *i) { Cb *x = cb_get(c); outside(x, "upload"); for (u32 k = 0; k < i->regionCount; k++) if (i->pRegions[k].imageSubresource.aspectMask != VK_IMAGE_ASPECT_STENCIL_BIT) use(x, i->dstImage, SUBR(i->pRegions[k].imageSubresource), i->dstImageLayout, VK_PIPELINE_STAGE_2_COPY_BIT, true, "đích upload"); real.vkCmdCopyBufferToImage2(c, i); }
static void w_i2b(VkCommandBuffer c, const VkCopyImageToBufferInfo2 *i) { Cb *x = cb_get(c); outside(x, "readback"); for (u32 k = 0; k < i->regionCount; k++) use(x, i->srcImage, SUBR(i->pRegions[k].imageSubresource), i->srcImageLayout, VK_PIPELINE_STAGE_2_COPY_BIT, false, "nguồn readback"); real.vkCmdCopyImageToBuffer2(c, i); }
static void w_clr(VkCommandBuffer c, VkImage m, VkImageLayout l, const VkClearColorValue *v, u32 n, const VkImageSubresourceRange *r) { Cb *x = cb_get(c); outside(x, "clear"); use(x, m, r->baseMipLevel, r->levelCount, r->baseArrayLayer, r->layerCount, l, VK_PIPELINE_STAGE_2_CLEAR_BIT, true, "clear"); real.vkCmdClearColorImage(c, m, l, v, n, r); }
static u64 wide(u64 s) { if (s & VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT) s |= VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_RESOLVE_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT; return s & (1ull << 16) ? ~0ull : s; }
static void replay(Cb *c) {
    for (int k = 0; k < c->n; k++) {
        Ev *e = &c->e[k]; if (e->kind == 1) { for (u32 j = 0; j < imgs.cap; j++) { Img *x = imgs.e[j].v; if (x) for (u32 s = 0; s < x->mips * x->layers; s++) if (wide(e->ss) & (x->s[s].ws | x->s[s].vis)) x->s[s].vis |= wide(e->ds); } continue; }
        Img *x = *slot(&imgs, (u64)e->img); if (!x) continue; // ảnh của swapchain
        for (u32 m = e->m; m < x->mips && m - e->m < e->mips; m++) for (u32 l = e->l; l < x->layers && l - e->l < e->layers; l++) {
            Sub *s = &x->s[l * x->mips + m]; bool chain = !(s->ws | s->rs) || ((wide(e->ss) & s->ws) == s->ws || (wide(e->ss) & s->vis));
            if (e->kind == 0) { if (e->a != s->lay && e->a) bad("rào chắn mip %u lớp %u khai layout %d, thật ra %d", m, l, e->a, s->lay); if (!chain) bad("rào chắn không chờ lần ghi trước (tầng %llx, chờ %llx)", (unsigned long long)s->ws, (unsigned long long)e->ss); if (e->a != e->b && s->rs && (wide(e->ss) & s->rs) != s->rs) bad("đổi layout không chờ tầng còn đang đọc (%llx, chờ %llx)", (unsigned long long)s->rs, (unsigned long long)e->ss); if (e->a != e->b) s->ws = 0, s->vis = wide(e->ds), s->rs = 0; else s->vis |= wide(e->ds); s->lay = e->b; if (!s->ws) s->ws = e->ds; }
            else {
                if (e->a != s->lay) bad("%s: mip %u lớp %u khai layout %d, thật ra %d", e->what, m, l, e->a, s->lay);
                if (s->ws && (s->vis & e->ds) != e->ds && !(e->write && !strcmp(e->what, "UAV") && s->ws == e->ds)) bad("%s: thiếu rào chắn (ghi ở %llx, đã thấy %llx, dùng ở %llx)", e->what, (unsigned long long)s->ws, (unsigned long long)s->vis, (unsigned long long)e->ds);
                if (e->write) s->ws = e->ds, s->vis = 0, s->rs = 0; else s->rs |= e->ds;
            }
        }
    }
    c->n = 0;
}
static VkResult w_submit(VkQueue q, u32 n, const VkSubmitInfo2 *i, VkFence f) { pthread_mutex_lock(&mu); for (u32 k = 0; k < n; k++) for (u32 j = 0; j < i[k].commandBufferInfoCount; j++) { void *c = *slot(&cbs, (u64)i[k].pCommandBufferInfos[j].commandBuffer); if (c) replay(c); } pthread_mutex_unlock(&mu); return real.vkQueueSubmit2(q, n, i, f); }
static void w_dimg(VkDevice d, VkImage i, const VkAllocationCallbacks *a) { pthread_mutex_lock(&mu); *slot(&imgs, (u64)i) = NULL; pthread_mutex_unlock(&mu); real.vkDestroyImage(d, i, a); }
void gfx_soat(Dev *d) {
    if (real.h || getenv("GFX_THU_NHANH")) return; // GFX_THU_NHANH=1: đo tốc độ, không soát
    real = *d; d->vkCreateImage = w_img; d->vkDestroyImage = w_dimg; d->vkCreateImageView = w_view; d->vkCreatePipelineLayout = w_pl; d->vkCreateDescriptorSetLayout = w_dsl; d->vkCreateGraphicsPipelines = w_gp; d->vkCreateComputePipelines = w_cp; d->vkAllocateDescriptorSets = w_alloc; d->vkUpdateDescriptorSets = w_upd;
    d->vkBeginCommandBuffer = w_begin; d->vkEndCommandBuffer = w_end; d->vkCmdPipelineBarrier2 = w_bar; d->vkCmdBeginRendering = w_render; d->vkCmdEndRendering = w_endr; d->vkCmdBindPipeline = w_bind; d->vkCmdBindDescriptorSets = w_sets; d->vkCmdDraw = w_draw; d->vkCmdDrawIndexed = w_drawi; d->vkCmdDrawIndirect = w_ind; d->vkCmdDrawIndexedIndirect = w_indi;
    d->vkCmdDispatch = w_disp; d->vkCmdDispatchIndirect = w_dispi; d->vkCmdCopyBuffer2 = w_cpb; d->vkCmdFillBuffer = w_fill; d->vkCmdCopyImage2 = w_cpi; d->vkCmdResolveImage2 = w_res; d->vkCmdBlitImage2 = w_blit; d->vkCmdCopyBufferToImage2 = w_b2i; d->vkCmdCopyImageToBuffer2 = w_i2b; d->vkCmdClearColorImage = w_clr; d->vkQueueSubmit2 = w_submit;
}
bool __real_gpu_alloc(Dev *d, const VkMemoryRequirements *q, int kind, bool linear, bool dedicated, VkImage image, VkBuffer buffer, GpuMem *out);
bool __wrap_gpu_alloc(Dev *d, const VkMemoryRequirements *q, int kind, bool linear, bool dedicated, VkImage image, VkBuffer buffer, GpuMem *out) { // GFX_THU_THIEU: giả GPU có bộ nhớ riêng mà CPU không thấy
    static int hide = -1; if (hide < 0) hide = getenv("GFX_THU_THIEU") != NULL;
    bool r = __real_gpu_alloc(d, q, kind, linear, dedicated, image, buffer, out); if (r && hide && kind == MEM_GPU) out->map = NULL;
    return r;
}
