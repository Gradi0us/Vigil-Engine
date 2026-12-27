// gcc -std=gnu11 -O2 -Wall -Wextra -Werror tests/d3d_scope.c -o /tmp/d3d_scope
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <vulkan/vulkan.h>
typedef uint32_t u32;
enum { OPT_GPU_SCOPE };
static bool narrow;
static int hits;
static bool opt_on(int id) { assert(id == OPT_GPU_SCOPE); return narrow; }
static void opt_count(int id, int n) { assert(id == OPT_GPU_SCOPE); hits += n; }
#include "../d3d_scope.inc"

typedef struct { VkPhysicalDevice phys; PFN_vkGetPhysicalDeviceImageFormatProperties2 vkGetPhysicalDeviceImageFormatProperties2; } Dev;
typedef struct { VkFormat depth, srgb; u32 typeless; } DxFmt;
static const DxFmt family = { .typeless = 9 };
static const DxFmt *dx_format(u32 f) { return f == 9 ? &family : NULL; }
static bool bc_is(VkFormat f) { return f == VK_FORMAT_BC1_RGB_UNORM_BLOCK; }
#include "../d3d_fixed.inc"
#include "../bo_nho_gpu.h"
typedef struct { VkImageFormatListCreateInfo i; VkFormat f[12]; bool limited; } FmtList;
#include "../d3d_rt.inc"

static bool unsupported;
static VKAPI_ATTR VkResult VKAPI_CALL probe(VkPhysicalDevice device, const VkPhysicalDeviceImageFormatInfo2 *q,
                                           VkImageFormatProperties2 *p) {
    assert(!device && q->flags == (q->pNext ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT :
                                  VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT));
    assert(q->usage == (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
    p->imageFormatProperties = (VkImageFormatProperties){
        .maxExtent = { 1024, 1024, 1 }, .maxMipLevels = 10, .maxArrayLayers = 6,
        .sampleCounts = VK_SAMPLE_COUNT_1_BIT
    };
    return unsupported ? VK_ERROR_FORMAT_NOT_SUPPORTED : VK_SUCCESS;
}
static void test_format(void) {
    Dev v = { .vkGetPhysicalDeviceImageFormatProperties2 = probe };
    VkImageCreateInfo i = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &family,
        .flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT |
                 VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
        .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R16G16B16A16_SFLOAT,
        .extent = { 512, 512, 1 }, .mipLevels = 1, .arrayLayers = 6, .samples = VK_SAMPLE_COUNT_1_BIT,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
    };
    VkImageCreateInfo rt = i;
    FmtList fl = {0};
    rt.format = VK_FORMAT_R8G8B8A8_UNORM;
    rt.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    assert(!rt_views(&v, &rt, &fl, false));
    unsupported = true;
    assert(!rt_views(&v, &rt, &fl, true) && rt.pNext == &family);
    unsupported = false;
    assert(rt_views(&v, &rt, &fl, true) && rt.pNext == &fl.i && fl.limited);
    assert(fl.i.viewFormatCount == 2 && fl.i.pViewFormats == fl.f &&
           fl.f[0] == rt.format && fl.f[1] == VK_FORMAT_R8G8B8A8_SRGB);
    VkImageCreateFlags orig = i.flags;
    assert(fixed_format(&v, &i, &family, 9));
    DxFmt twin = { .srgb = VK_FORMAT_R8G8B8A8_SRGB };
    assert(fixed_format(&v, &i, &twin, 28));
    i.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    assert(fixed_format(&v, &i, &family, 10));
    i.usage &= ~VK_IMAGE_USAGE_STORAGE_BIT;
    unsupported = true;
    assert(fixed_format(&v, &i, &family, 10));
    unsupported = false;
    i.samples = VK_SAMPLE_COUNT_4_BIT;
    assert(fixed_format(&v, &i, &family, 10));
    assert(i.flags == orig && i.pNext == &family);
    i.samples = VK_SAMPLE_COUNT_1_BIT;
    assert(!fixed_format(&v, &i, &family, 10));
    assert(i.flags == VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT && !i.pNext);
}
int main(void) {
    test_format();
    for (u32 s = 0; s < 16384; s++) {
        VkPipelineStageFlags2 old = 0, stage = 0;
        VkAccessFlags2 a = 0, b = 0;
        narrow = false;
        state_masks(s, false, &old, &a);
        narrow = true;
        state_masks(s, false, &stage, &b);
        assert(a == b);
        if (!(s & 9)) { assert(old == stage); continue; }
        assert(old & VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT);
        assert(!(stage & VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT));
        assert(stage & VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT);
        assert(stage & VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
        assert(stage & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
        if (s & 1) assert(stage & VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT);
        if (s & 8) assert(stage & VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT);
    }
    assert(hits == 12288);
    return 0;
}
