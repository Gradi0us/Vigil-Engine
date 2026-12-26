// Hợp các scissor đang có viewport. Điểm và đường có thể tràn biên viewport.
#pragma once
typedef struct { i64 x, y, r, b; bool any, unknown; } DrawArea;
static void area_add(DrawArea *a, const VkViewport *vp, int nv, const VkRect2D *sc, int ns, bool enabled, bool triangles) {
    if ((!enabled && !triangles) || nv < 1 || (enabled && ns < nv)) { a->unknown = true; return; }
    for (int k = 0; k < nv; k++) {
        if (!(vp[k].width > 0 && vp[k].height > 0)) { a->unknown = true; return; }
        i64 x = 0, y = 0, r = 0x7fffffff, b = 0x7fffffff;
        if (enabled) {
            x = sc[k].offset.x; y = sc[k].offset.y;
            r = x + sc[k].extent.width; b = y + sc[k].extent.height;
        }
        // Tam giác tô kín, chừa một điểm cho làm tròn và phép lật Y.
        if (triangles) {
            double left = vp[k].x, top = vp[k].y, right = left + vp[k].width, bottom = top + vp[k].height;
            if (!(left >= -65536 && top >= -65536 && right <= 65536 && bottom <= 65536)) { a->unknown = true; return; }
            x = MAX(x, (i64)left - 1); y = MAX(y, (i64)top - 1);
            r = MIN(r, (i64)right + 2); b = MIN(b, (i64)bottom + 2);
        }
        if (x >= r || y >= b) continue;
        if (!a->any) { *a = (DrawArea){ x, y, r, b, true, a->unknown }; continue; }
        a->x = MIN(a->x, x); a->y = MIN(a->y, y);
        a->r = MAX(a->r, r); a->b = MAX(a->b, b);
    }
}
static bool area_keep(const VkRenderingAttachmentInfo *p) {
    return !p || (p->loadOp == VK_ATTACHMENT_LOAD_OP_LOAD && p->storeOp == VK_ATTACHMENT_STORE_OP_STORE && !p->resolveMode);
}
static bool area_apply(Dev *d, VkRenderingInfo *i, DrawArea a, const VkFormat *fmt, VkFormat z, VkFormat s) {
    if (!a.any || a.unknown || !d->area_grid || !area_keep(i->pDepthAttachment) || !area_keep(i->pStencilAttachment)) return false;
    for (u32 k = 0; k < i->colorAttachmentCount; k++)
        if (!fmt[k] || !area_keep(i->pColorAttachments + k)) return false;
    i64 w = i->renderArea.extent.width, h = i->renderArea.extent.height;
    if (a.x <= 0 && a.y <= 0 && a.r >= w && a.b >= h) return false;
    if (a.r <= 0 || a.b <= 0 || a.x >= w || a.y >= h) return false;
    AreaInfo info = { (VkStructureType)1000470003, NULL, 0, i->colorAttachmentCount, fmt, z, s };
    VkExtent2D grid = { 0 };
    d->area_grid(d->h, &info, &grid);
    if (d->area_test) grid = (VkExtent2D){ d->area_test, d->area_test };
    i64 dx = grid.width, dy = grid.height;
    if (!dx || !dy) return false;
    i64 x = MAX(a.x, 0) / dx * dx, y = MAX(a.y, 0) / dy * dy;
    i64 r = MIN(w, (a.r + dx - 1) / dx * dx), b = MIN(h, (a.b + dy - 1) / dy * dy);
    i64 saved = w * h - (r - x) * (b - y);
    if (!saved) return false;
    i->renderArea = (VkRect2D){ { (i32)x, (i32)y }, { (u32)(r - x), (u32)(b - y) } };
    opt_count(OPT_GPU_AREA, (u64)(saved * 10000 / (w * h)));
    return true;
}
