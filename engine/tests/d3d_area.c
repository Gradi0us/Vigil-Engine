// Không cần GPU. Giả lập lưới 8 x 6 để bắt cả phép căn sai theo luỹ thừa hai.
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <vulkan/vulkan.h>
typedef int64_t i64;
typedef int32_t i32;
typedef uint32_t u32;
typedef uint64_t u64;
#define MIN(a,b) ((a) < (b) ? (a) : (b))
#define MAX(a,b) ((a) > (b) ? (a) : (b))
typedef struct { VkStructureType type; const void *next; u32 mask, n; const VkFormat *fmt; VkFormat z, s; } AreaInfo;
typedef struct { VkDevice h; void (*area_grid)(VkDevice, const AreaInfo *, VkExtent2D *); unsigned area_test; } Dev;
enum { OPT_GPU_AREA };
static int hits;
static u64 total;
static void opt_count(int id, u64 gain) { assert(id == OPT_GPU_AREA); hits++; total += gain; }
#include "../d3d_area.h"
static void grid(VkDevice device, const AreaInfo *info, VkExtent2D *step) {
    (void)device;
    assert(info->n == 1 && info->fmt[0] == VK_FORMAT_R8G8B8A8_UNORM);
    step->width = 8; step->height = 6;
}
int main(void) {
    Dev dev = { .area_grid = grid };
    VkRenderingAttachmentInfo col = { .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
    VkRenderingInfo i = { .renderArea.extent = { 63, 47 }, .colorAttachmentCount = 1, .pColorAttachments = &col };
    VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
    VkViewport vp[] = { { -4, -8, 64, 64, 0, 1 }, { 0, 0, 63, 47, 0, 1 } };
    VkRect2D sc[] = { { { 10, 8 }, { 5, 6 } }, { { 42, 29 }, { 4, 3 } } };
    DrawArea a = { 0 };
    area_add(&a, vp, 2, sc, 2, true, true);
    assert(area_apply(&dev, &i, a, &fmt, 0, 0));
    assert(i.renderArea.offset.x == 8 && i.renderArea.offset.y == 6);
    assert(i.renderArea.extent.width == 40 && i.renderArea.extent.height == 30);
    assert(hits == 1 && total == (63*47-40*30)*10000/(63*47));
    i.renderArea = (VkRect2D){ { 0, 0 }, { 63, 47 } };
    col.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    assert(!area_apply(&dev, &i, a, &fmt, 0, 0));
    col.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; col.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
    assert(!area_apply(&dev, &i, a, &fmt, 0, 0));
    col.resolveMode = VK_RESOLVE_MODE_NONE; col.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    assert(!area_apply(&dev, &i, a, &fmt, 0, 0));
    col.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    area_add(&a, vp, 2, sc, 1, true, true);
    assert(!area_apply(&dev, &i, a, &fmt, 0, 0));
    a = (DrawArea){ 0 }; vp[0].width = 17.5f;
    area_add(&a, vp, 1, NULL, 0, false, true);
    assert(area_apply(&dev, &i, a, &fmt, 0, 0));
    assert(i.renderArea.offset.x == 0 && i.renderArea.extent.width == 16 && i.renderArea.extent.height == 47);
    assert(hits == 2);
    return 0;
}
