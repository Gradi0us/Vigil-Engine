// gcc -std=gnu11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections tests/d12_tile.c -Wl,--gc-sections -o d12_tile
#include "../nt_d3d12.c"
#include <assert.h>
_Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT];

int main(void) {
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
