#include <assert.h>
#include "../d3d_vrs.h"

int main(void) {
    VkPhysicalDeviceFragmentShadingRateKHR modes[] = {
        {.fragmentSize = {2, 1}, .sampleCounts = VK_SAMPLE_COUNT_1_BIT},
        {.fragmentSize = {2, 2}, .sampleCounts = VK_SAMPLE_COUNT_4_BIT},
    };
    assert(!vrs_has_2x2(NULL, 0));
    assert(!vrs_has_2x2(modes, 2));
    modes[1].sampleCounts |= VK_SAMPLE_COUNT_1_BIT;
    assert(vrs_has_2x2(modes, 2));
    uint32_t words[] = {0x07230203u, 0x10600, 0, 40, 0, (4u<<16)|71, 1, 30, 0, (1u<<16)|253};
    assert(!vrs_color_only(NULL, 10));
    assert(!vrs_color_only(words, 8));
    assert(vrs_color_only(words, 10));
    words[7]=11; words[8]=22;
    assert(!vrs_color_only(words, 10)); // FragDepth
    words[8]=20; assert(!vrs_color_only(words,10));
    words[7]=30;
    uint32_t reject[] = {252, 4416, 5380, 99, 227, 242, 5364, 5365};
    for (size_t i = 0; i < sizeof reject / sizeof reject[0]; i++) {
        words[9]=(1u<<16)|reject[i];
        assert(!vrs_color_only(words,10));
    }
    words[9]=0;
    assert(!vrs_color_only(words,10));
    words[5]=(5u<<16)|72; words[8]=11; words[9]=5014;
    assert(!vrs_color_only(words,10)); // MemberDecorate FragStencilRefEXT
    return 0;
}
