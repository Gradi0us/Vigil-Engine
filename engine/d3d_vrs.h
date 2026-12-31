// Thử VRS cho MRT đục. Cần kiểm tra cả tính năng, tốc độ thực và shader.
// Mặc định giữ 1x1. Không công bố thêm khả năng VRS của D3D cho ứng dụng.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>

static inline bool vrs_has_2x2(const VkPhysicalDeviceFragmentShadingRateKHR *rates, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (rates[i].fragmentSize.width == 2 && rates[i].fragmentSize.height == 2 &&
            (rates[i].sampleCounts & VK_SAMPLE_COUNT_1_BIT)) return true;
    return false;
}

// Chỉ xét SPIR-V đã dịch trước khi trả bộ đệm code. Không giảm tần suất
// discard, ghi dữ liệu, xuất độ sâu, sample mask hay interlock.
static inline bool vrs_color_only(const uint32_t *code, size_t n) {
    if (!code || n < 6 || code[0] != 0x07230203u) return false;
    for (size_t i = 5; i < n;) {
        unsigned op = code[i] & 65535, count = code[i] >> 16;
        if (!count || count > n-i) return false;
        if (op == 252 || op == 4416 || op == 5380 || // Kill, TerminateInvocation, DemoteToHelperInvocation
            op == 99 || (op >= 227 && op <= 242) || // ImageWrite / atomics
            op == 5364 || op == 5365) return false; // Begin/EndInvocationInterlockEXT
        if (op == 71 || op == 72) { // Decorate / MemberDecorate
            unsigned dec = op == 71 ? 2 : 3;
            if (count <= dec) return false;
            if (code[i+dec] == 11) { // BuiltIn
                if (count <= dec+1) return false;
                unsigned id = code[i+dec+1];
                if (id == 18 || id == 19 || id == 20 || id == 22 || id == 5014) return false;
            }
        }
        i += count;
    }
    return true;
}
