// Gọi Vulkan rồi in kết quả. Cùng mã nguồn dịch được cho Windows và cho Linux: hai bản phải in giống hệt nhau trên cùng một driver.
// Phủ: hỏi khả năng, chuỗi pNext, tham số số thực, 32 và 64 bit, tham số trên ngăn xếp, giá trị trả về, callback, mã lỗi, vẽ ẩn rồi đọc ngược.
// Windows: x86_64-w64-mingw32-gcc -O2 -static -idirafter /usr/include vkinfo.c     Linux: gcc -O2 vkinfo.c -ldl
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <dlfcn.h>
#endif

// GLSL gốc:
// #version 450
// layout(push_constant) uniform P { vec4 scale; } p;
// layout(location=0) out vec3 c;
// void main() { vec2 at = vec2(gl_VertexIndex == 1 ? 1 : gl_VertexIndex == 2 ? 0 : -1, gl_VertexIndex == 2 ? 1 : -1); gl_Position = vec4(at * p.scale.xy, 0.5, 1); c = vec3(gl_VertexIndex == 0, gl_VertexIndex == 1, gl_VertexIndex == 2); }
// #version 450
// layout(location=0) in vec3 c; layout(location=0) out vec4 o;
// void main() { o = vec4(c, 1); }
static const uint32_t vs_code[] = {
    0x7230203,0x10000,0x8000b,0x49,0x0,0x20011,0x1,0x6000b,0x1,0x4c534c47,0x6474732e,0x3035342e,0x0,0x3000e,
    0x0,0x1,0x8000f,0x0,0x4,0x6e69616d,0x0,0xc,0x29,0x3c,0x40047,0xc,0xb,0x2a,
    0x30047,0x27,0x2,0x50048,0x27,0x0,0xb,0x0,0x50048,0x27,0x1,0xb,0x1,0x50048,
    0x27,0x2,0xb,0x3,0x50048,0x27,0x3,0xb,0x4,0x30047,0x2b,0x2,0x50048,0x2b,
    0x0,0x23,0x0,0x40047,0x3c,0x1e,0x0,0x20013,0x2,0x30021,0x3,0x2,0x30016,0x6,
    0x20,0x40017,0x7,0x6,0x2,0x40015,0xa,0x20,0x1,0x40020,0xb,0x1,0xa,0x4003b,
    0xb,0xc,0x1,0x4002b,0xa,0xe,0x1,0x20014,0xf,0x4002b,0xa,0x17,0x2,0x4002b,
    0xa,0x19,0x0,0x4002b,0xa,0x1a,0xffffffff,0x40017,0x23,0x6,0x4,0x40015,0x24,0x20,
    0x0,0x4002b,0x24,0x25,0x1,0x4001c,0x26,0x6,0x25,0x6001e,0x27,0x23,0x6,0x26,
    0x26,0x40020,0x28,0x3,0x27,0x4003b,0x28,0x29,0x3,0x3001e,0x2b,0x23,0x40020,0x2c,
    0x9,0x2b,0x4003b,0x2c,0x2d,0x9,0x40020,0x2e,0x9,0x23,0x4002b,0x6,0x33,0x3f000000,
    0x4002b,0x6,0x34,0x3f800000,0x40020,0x38,0x3,0x23,0x40017,0x3a,0x6,0x3,0x40020,0x3b,
    0x3,0x3a,0x4003b,0x3b,0x3c,0x3,0x4002b,0x6,0x3f,0x0,0x50036,0x2,0x4,0x0,
    0x3,0x200f8,0x5,0x4003d,0xa,0xd,0xc,0x500aa,0xf,0x10,0xd,0xe,0x300f7,0x14,
    0x0,0x400fa,0x10,0x13,0x15,0x200f8,0x13,0x200f9,0x14,0x200f8,0x15,0x500aa,0xf,0x18,
    0xd,0x17,0x600a9,0xa,0x1b,0x18,0x19,0x1a,0x200f9,0x14,0x200f8,0x14,0x700f5,0xa,
    0x48,0xe,0x13,0x1b,0x15,0x4006f,0x6,0x1d,0x48,0x500aa,0xf,0x1f,0xd,0x17,
    0x600a9,0xa,0x20,0x1f,0xe,0x1a,0x4006f,0x6,0x21,0x20,0x50050,0x7,0x22,0x1d,
    0x21,0x50041,0x2e,0x2f,0x2d,0x19,0x4003d,0x23,0x30,0x2f,0x7004f,0x7,0x31,0x30,
    0x30,0x0,0x1,0x50085,0x7,0x32,0x22,0x31,0x50051,0x6,0x35,0x32,0x0,0x50051,
    0x6,0x36,0x32,0x1,0x70050,0x23,0x37,0x35,0x36,0x33,0x34,0x50041,0x38,0x39,
    0x29,0x19,0x3003e,0x39,0x37,0x500aa,0xf,0x3e,0xd,0x19,0x600a9,0x6,0x40,0x3e,
    0x34,0x3f,0x600a9,0x6,0x43,0x10,0x34,0x3f,0x600a9,0x6,0x46,0x1f,0x34,0x3f,
    0x60050,0x3a,0x47,0x40,0x43,0x46,0x3003e,0x3c,0x47,0x100fd,0x10038,
};
static const uint32_t fs_code[] = {
    0x7230203,0x10000,0x8000b,0x13,0x0,0x20011,0x1,0x6000b,0x1,0x4c534c47,0x6474732e,0x3035342e,0x0,0x3000e,
    0x0,0x1,0x7000f,0x4,0x4,0x6e69616d,0x0,0x9,0xc,0x30010,0x4,0x7,0x40047,0x9,
    0x1e,0x0,0x40047,0xc,0x1e,0x0,0x20013,0x2,0x30021,0x3,0x2,0x30016,0x6,0x20,
    0x40017,0x7,0x6,0x4,0x40020,0x8,0x3,0x7,0x4003b,0x8,0x9,0x3,0x40017,0xa,
    0x6,0x3,0x40020,0xb,0x1,0xa,0x4003b,0xb,0xc,0x1,0x4002b,0x6,0xe,0x3f800000,
    0x50036,0x2,0x4,0x0,0x3,0x200f8,0x5,0x4003d,0xa,0xd,0xc,0x50051,0x6,0xf,
    0xd,0x0,0x50051,0x6,0x10,0xd,0x1,0x50051,0x6,0x11,0xd,0x2,0x70050,0x7,
    0x12,0xf,0x10,0x11,0xe,0x3003e,0x9,0x12,0x100fd,0x10038,
};

#define GLOBAL(X) X(vkEnumerateInstanceVersion) X(vkCreateInstance) X(vkEnumerateInstanceExtensionProperties)
#define INSTANCE(X) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceFormatProperties) X(vkGetPhysicalDeviceImageFormatProperties) X(vkGetPhysicalDeviceSparseImageFormatProperties) X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkDestroyInstance) \
    X(vkCreateDebugUtilsMessengerEXT) X(vkDestroyDebugUtilsMessengerEXT) X(vkSubmitDebugUtilsMessageEXT)
#define DEVICE(X) X(vkGetDeviceQueue) X(vkGetDeviceQueue2) X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkGetImageSubresourceLayout) X(vkBindImageMemory2) X(vkAllocateMemory) X(vkFreeMemory) X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkCreateBuffer) X(vkDestroyBuffer) \
    X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) X(vkGetBufferDeviceAddress) X(vkMapMemory) X(vkFlushMappedMemoryRanges) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
    X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdBindPipeline) X(vkCmdPushConstants) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetLineWidth) X(vkCmdSetDepthBias) X(vkCmdSetBlendConstants) X(vkCmdSetDepthBounds) X(vkCmdSetStencilReference) \
    X(vkCmdDraw) X(vkCmdDrawIndirect) X(vkCmdPipelineBarrier) X(vkCmdPipelineBarrier2) X(vkCmdCopyImageToBuffer) X(vkCmdCopyBuffer) X(vkCmdFillBuffer) X(vkCmdUpdateBuffer) X(vkCmdBlitImage) X(vkCmdClearColorImage) X(vkCreateQueryPool) X(vkDestroyQueryPool) \
    X(vkCmdResetQueryPool) X(vkCmdBeginQuery) X(vkCmdEndQuery) X(vkGetQueryPoolResults) X(vkCreateFence) X(vkDestroyFence) X(vkGetFenceStatus) X(vkWaitForFences) X(vkResetFences) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkSignalSemaphore) \
    X(vkWaitSemaphores) X(vkGetSemaphoreCounterValue) X(vkQueueSubmit) X(vkQueueSubmit2) X(vkQueueWaitIdle) X(vkCreateEvent) X(vkDestroyEvent) X(vkSetEvent) X(vkGetEventStatus) X(vkDeviceWaitIdle) X(vkDestroyDevice)
#define X(n) static PFN_##n n;
GLOBAL(X) INSTANCE(X) DEVICE(X)
#undef X

static uint64_t hash(const void *p, size_t n) { const uint8_t *b = p; uint64_t h = 14695981039346656037ull; while (n--) h = (h ^ *b++) * 1099511628211ull; return h; }
#define SHOW(name, v) printf("%s: %d\n", name, (int)(v))
#define OK(x) do { VkResult r_ = (x); if (r_) { printf("SAI " #x ": %d\n", r_); exit(1); } } while (0)
static int heard; static char heard_text[64];
static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT *d, void *user) {
    if (d->pMessageIdName && !strcmp(d->pMessageIdName, "thu")) { heard += *(int *)user + (int)sev + (int)type; snprintf(heard_text, sizeof(heard_text), "%s", d->pMessage); }
    return VK_FALSE;
}
static VkPhysicalDevice gpu; static VkDevice dev; static VkPhysicalDeviceMemoryProperties mp;
static VkDeviceMemory memory(VkMemoryRequirements q, uint32_t want) {
    VkMemoryAllocateFlagsInfo fl = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
    VkMemoryAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &fl, .allocationSize = q.size };
    for (; a.memoryTypeIndex < mp.memoryTypeCount; a.memoryTypeIndex++) if (q.memoryTypeBits >> a.memoryTypeIndex & 1 && (mp.memoryTypes[a.memoryTypeIndex].propertyFlags & want) == want) break;
    VkDeviceMemory m; OK(vkAllocateMemory(dev, &a, NULL, &m)); return m;
}
static VkShaderModule module(const uint32_t *code, size_t n) { VkShaderModuleCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = code }; VkShaderModule m; OK(vkCreateShaderModule(dev, &i, NULL, &m)); return m; }

int main(void) {
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
#ifdef _WIN32
    _setmode(1, _O_BINARY);
    HMODULE lib = LoadLibraryA("vulkan-1.dll");
    vkGetInstanceProcAddr = lib ? (PFN_vkGetInstanceProcAddr)(void *)GetProcAddress(lib, "vkGetInstanceProcAddr") : NULL;
#else
    void *lib = dlopen("libvulkan.so.1", RTLD_NOW);
    vkGetInstanceProcAddr = lib ? (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr") : NULL;
#endif
    if (!vkGetInstanceProcAddr) { puts("SAI không có Vulkan"); return 1; }
#define X(n) n = (PFN_##n)vkGetInstanceProcAddr(NULL, #n);
    GLOBAL(X)
#undef X
    uint32_t n = 0; vkEnumerateInstanceVersion(&n); printf("instance %u.%u.%u\n", n >> 22, n >> 12 & 0x3ff, n & 0xfff);
    SHOW("vkGetInstanceProcAddr(NULL, vkCreateDevice) là NULL", !vkGetInstanceProcAddr(NULL, "vkCreateDevice"));
    const char *odd[] = { "VK_KHONG_co_that" }, *ie[] = { "VK_EXT_debug_utils" };
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "vkinfo", .apiVersion = VK_API_VERSION_1_3 };
    int bonus = 1000;
    VkDebugUtilsMessengerCreateInfoEXT mi = { .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT, .messageSeverity = 0x1111, .messageType = 7, .pfnUserCallback = on_message, .pUserData = &bonus };
    VkInstanceCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app, .enabledExtensionCount = 1, .ppEnabledExtensionNames = odd };
    VkInstance inst; SHOW("instance với phần mở rộng lạ", vkCreateInstance(&ii, NULL, &inst));
    ii.ppEnabledExtensionNames = ie; ii.pNext = &mi;
    OK(vkCreateInstance(&ii, NULL, &inst));
#define X(n) if (!(n = (PFN_##n)vkGetInstanceProcAddr(inst, #n))) { puts("SAI thiếu " #n); return 1; }
    INSTANCE(X)
#undef X
    SHOW("callback còn nguyên trong struct của chương trình", mi.pfnUserCallback == on_message && mi.pUserData == &bonus);
    VkDebugUtilsMessengerEXT msg; OK(vkCreateDebugUtilsMessengerEXT(inst, &mi, NULL, &msg));
    VkDebugUtilsMessengerCallbackDataEXT cd = { .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT, .pMessageIdName = "thu", .pMessage = "xin chào từ driver" };
    vkSubmitDebugUtilsMessageEXT(inst, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &cd);
    printf("callback: %d, \"%s\"\n", heard, heard_text);
    vkDestroyDebugUtilsMessengerEXT(inst, msg, NULL);
    vkSubmitDebugUtilsMessageEXT(inst, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &cd); SHOW("callback sau khi hủy", heard);

    n = 1; vkEnumeratePhysicalDevices(inst, &n, &gpu); vkGetPhysicalDeviceMemoryProperties(gpu, &mp);
    VkPhysicalDeviceVulkan12Properties p12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES }; VkPhysicalDeviceVulkan13Properties p13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES, .pNext = &p12 };
    VkPhysicalDeviceProperties2 p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &p13 }; vkGetPhysicalDeviceProperties2(gpu, &p);
    printf("GPU: %s, %s %s, API %x\n", p.properties.deviceName, p12.driverName, p12.driverInfo, p.properties.apiVersion);
    printf("giới hạn: %u %u %u %llu %g %g %g %zu\n", p.properties.limits.maxImageDimension2D, p.properties.limits.maxPushConstantsSize, p.properties.limits.maxBoundDescriptorSets, (unsigned long long)p.properties.limits.nonCoherentAtomSize,
        p.properties.limits.maxSamplerAnisotropy, p.properties.limits.lineWidthRange[1], p.properties.limits.timestampPeriod, p.properties.limits.minMemoryMapAlignment);
    printf("băm giới hạn: %016llx\n", (unsigned long long)hash(&p.properties.limits.maxImageDimension1D, 4 * 9));
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES }; VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceFeatures2 f = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f13 }; vkGetPhysicalDeviceFeatures2(gpu, &f);
    printf("băm tính năng: %016llx %016llx %016llx\n", (unsigned long long)hash(&f.features, sizeof(f.features)), (unsigned long long)hash(&f12.samplerMirrorClampToEdge, 4 * 47), (unsigned long long)hash(&f13.robustImageAccess, 4 * 15));
    VkQueueFamilyProperties qf[8]; n = 8; vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, qf); for (uint32_t k = 0; k < n; k++) printf("hàng đợi %u: %x x%u\n", k, qf[k].queueFlags, qf[k].queueCount);
    for (uint32_t k = 0; k < mp.memoryTypeCount; k++) printf("loại nhớ %u: %x\n", k, mp.memoryTypes[k].propertyFlags);
    uint64_t h = 0; for (int k = 0; k < 185; k++) { VkFormatProperties fp; vkGetPhysicalDeviceFormatProperties(gpu, (VkFormat)k, &fp); h = h * 31 + hash(&fp, sizeof(fp)); }
    printf("băm định dạng: %016llx\n", (unsigned long long)h);
    h = 0; for (int k = 0; k < 185; k++) { VkImageFormatProperties q = { 0 }; VkResult r = vkGetPhysicalDeviceImageFormatProperties(gpu, (VkFormat)k, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT, &q); h = h * 31 + (uint64_t)(r + 100) + q.maxMipLevels + q.sampleCounts; } // 7 tham số
    printf("băm định dạng ảnh: %016llx\n", (unsigned long long)h);

    float pr = 1; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &pr };
    VkPhysicalDeviceVulkan12Features e12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .timelineSemaphore = 1, .bufferDeviceAddress = 1 }; VkPhysicalDeviceVulkan13Features e13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &e12, .dynamicRendering = 1, .synchronization2 = 1 };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &e13, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 1, .ppEnabledExtensionNames = odd };
    SHOW("device với phần mở rộng lạ", vkCreateDevice(gpu, &di, NULL, &dev));
    di.enabledExtensionCount = 0; OK(vkCreateDevice(gpu, &di, NULL, &dev));
#define X(n) if (!(n = (PFN_##n)vkGetDeviceProcAddr(dev, #n))) { puts("SAI thiếu " #n); return 1; }
    DEVICE(X)
#undef X
    SHOW("vkGetDeviceProcAddr hàm cấp instance là NULL", !vkGetDeviceProcAddr(dev, "vkEnumeratePhysicalDevices")); SHOW("vkGetDeviceProcAddr swapchain chưa bật là NULL", !vkGetDeviceProcAddr(dev, "vkCreateSwapchainKHR"));
    VkQueue q, q2; vkGetDeviceQueue(dev, 0, 0, &q); VkDeviceQueueInfo2 q2i = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2 }; vkGetDeviceQueue2(dev, &q2i, &q2); SHOW("hai cách lấy hàng đợi", q == q2);

    enum { S = 128 };
    VkImageCreateInfo ic = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { S, S, 1 }, .mipLevels = 2, .arrayLayers = 1, .samples = 1, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
    VkImage img; OK(vkCreateImage(dev, &ic, NULL, &img)); VkMemoryRequirements mq; vkGetImageMemoryRequirements(dev, img, &mq); printf("ảnh cần %llu byte, căn %llu\n", (unsigned long long)mq.size, (unsigned long long)mq.alignment);
    VkDeviceMemory im = memory(mq, 0); VkBindImageMemoryInfo bi = { .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, .image = img, .memory = im }; OK(vkBindImageMemory2(dev, 1, &bi));
    VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ic.format, .subresourceRange = { 1, 0, 1, 0, 1 } }; VkImageView iv; OK(vkCreateImageView(dev, &vi, NULL, &iv));
    VkBufferCreateInfo bc = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = S * S * 4 * 3, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT };
    VkBuffer buf; OK(vkCreateBuffer(dev, &bc, NULL, &buf)); vkGetBufferMemoryRequirements(dev, buf, &mq); VkDeviceMemory bm = memory(mq, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); OK(vkBindBufferMemory(dev, buf, bm, 0));
    uint32_t *px; OK(vkMapMemory(dev, bm, 0, VK_WHOLE_SIZE, 0, (void **)&px)); memset(px, 0xee, bc.size);
    VkBufferDeviceAddressInfo ba = { .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buf }; SHOW("địa chỉ GPU đủ 64 bit", vkGetBufferDeviceAddress(dev, &ba) > 0xffffffffull);

    VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT, 0, 16 }; VkPipelineLayoutCreateInfo li = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr }; VkPipelineLayout lay; OK(vkCreatePipelineLayout(dev, &li, NULL, &lay));
    VkPipelineShaderStageCreateInfo st[2] = { { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = module(vs_code, sizeof(vs_code)), .pName = "main" }, { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = module(fs_code, sizeof(fs_code)), .pName = "main" } };
    VkPipelineVertexInputStateCreateInfo vin = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO }; VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .depthBiasEnable = 1, .lineWidth = 1 }; VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1 };
    VkPipelineColorBlendAttachmentState ca = { 1, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, 15 };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ca };
    VkDynamicState dy[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_LINE_WIDTH, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_DEPTH_BOUNDS, VK_DYNAMIC_STATE_STENCIL_REFERENCE };
    VkPipelineDynamicStateCreateInfo dn = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 7, .pDynamicStates = dy };
    VkPipelineRenderingCreateInfo ri = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &ic.format };
    VkGraphicsPipelineCreateInfo gi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2, .pStages = st, .pVertexInputState = &vin, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .pDynamicState = &dn, .layout = lay };
    VkPipelineCacheCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO }; VkPipelineCache pc; OK(vkCreatePipelineCache(dev, &pci, NULL, &pc));
    VkPipeline pipe; OK(vkCreateGraphicsPipelines(dev, pc, 1, &gi, NULL, &pipe));

    VkCommandPoolCreateInfo cpi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; VkCommandPool pool; OK(vkCreateCommandPool(dev, &cpi, NULL, &pool));
    VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 }; VkCommandBuffer c; OK(vkAllocateCommandBuffers(dev, &cai, &c));
    VkQueryPoolCreateInfo qpi = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_OCCLUSION, .queryCount = 2 }; VkQueryPool qp; OK(vkCreateQueryPool(dev, &qpi, NULL, &qp));
    VkCommandBufferBeginInfo cbi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; OK(vkBeginCommandBuffer(c, &cbi));
    vkCmdResetQueryPool(c, qp, 0, 2);
    VkImageMemoryBarrier ib = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = ~0u, .dstQueueFamilyIndex = ~0u, .image = img, .subresourceRange = { 1, 0, 2, 0, 1 } };
    vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &ib); // 10 tham số
    VkClearColorValue cc = { .float32 = { 0.2f, 0.4f, 0.6f, 1 } }; vkCmdClearColorImage(c, img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &ib.subresourceRange);
    VkMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
    VkDependencyInfo dep = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &mb }; vkCmdPipelineBarrier2(c, &dep);
    VkDrawIndirectCommand ind = { 3, 1, 0, 0 }; vkCmdUpdateBuffer(c, buf, S * S * 4 + 65536, sizeof(ind) & ~3u, &ind); vkCmdFillBuffer(c, buf, S * S * 4 + 60000, 256, 0x12345678); vkCmdPipelineBarrier2(c, &dep);
    VkRenderingAttachmentInfo ra = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = iv, .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
    VkRenderingInfo rn = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { S, S } }, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &ra };
    vkCmdBeginRendering(c, &rn); vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    VkViewport v = { 0, 0, S, S, 0, 1 }; vkCmdSetViewport(c, 0, 1, &v); vkCmdSetScissor(c, 0, 1, &rn.renderArea);
    vkCmdSetLineWidth(c, 1.0f); vkCmdSetDepthBias(c, 0.5f, 0.25f, 1.5f); vkCmdSetDepthBounds(c, 0.0f, 1.0f); vkCmdSetStencilReference(c, VK_STENCIL_FACE_FRONT_AND_BACK, 7);
    const float mix[4] = { 0.75f, 0.5f, 0.25f, 0.5f }, scale[4] = { 0.9f, 0.8f, 0, 0 }, less[4] = { 0.4f, -0.5f, 0, 0 };
    vkCmdSetBlendConstants(c, mix); vkCmdPushConstants(c, lay, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, scale);
    vkCmdBeginQuery(c, qp, 0, VK_QUERY_CONTROL_PRECISE_BIT); vkCmdDraw(c, 3, 1, 0, 0); vkCmdEndQuery(c, qp, 0);
    vkCmdPushConstants(c, lay, VK_SHADER_STAGE_VERTEX_BIT, 0, 16, less); vkCmdBeginQuery(c, qp, 1, VK_QUERY_CONTROL_PRECISE_BIT); vkCmdDrawIndirect(c, buf, S * S * 4 + 65536, 1, 16); vkCmdEndQuery(c, qp, 1);
    vkCmdEndRendering(c); vkCmdPipelineBarrier2(c, &dep);
    VkImageBlit bl = { { 1, 0, 0, 1 }, { { 0, 0, 0 }, { S, S, 1 } }, { 1, 1, 0, 1 }, { { 0, 0, 0 }, { S / 2, S / 2, 1 } } }; vkCmdBlitImage(c, img, VK_IMAGE_LAYOUT_GENERAL, img, VK_IMAGE_LAYOUT_GENERAL, 1, &bl, VK_FILTER_LINEAR); vkCmdPipelineBarrier2(c, &dep);
    VkBufferImageCopy cp[2] = { { 0, 0, 0, { 1, 0, 0, 1 }, { 0, 0, 0 }, { S, S, 1 } }, { S * S * 4, 0, 0, { 1, 1, 0, 1 }, { 0, 0, 0 }, { S / 2, S / 2, 1 } } }; vkCmdCopyImageToBuffer(c, img, VK_IMAGE_LAYOUT_GENERAL, buf, 2, cp);
    vkCmdPipelineBarrier2(c, &dep); OK(vkEndCommandBuffer(c));

    VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO }; VkFence fe; OK(vkCreateFence(dev, &fi, NULL, &fe)); SHOW("fence chưa báo", vkGetFenceStatus(dev, fe)); SHOW("chờ fence 1 ms", vkWaitForFences(dev, 1, &fe, 1, 1000000));
    VkSemaphoreTypeCreateInfo tl = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE, .initialValue = 0x100000005ull }; VkSemaphoreCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &tl }; VkSemaphore sm; OK(vkCreateSemaphore(dev, &si, NULL, &sm));
    VkSemaphoreSubmitInfo sw = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = sm, .value = 0x100000006ull, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT }, sg = sw; sg.value = 0x100000009ull;
    VkCommandBufferSubmitInfo cs = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = c };
    VkSubmitInfo2 s2 = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .waitSemaphoreInfoCount = 1, .pWaitSemaphoreInfos = &sw, .commandBufferInfoCount = 1, .pCommandBufferInfos = &cs, .signalSemaphoreInfoCount = 1, .pSignalSemaphoreInfos = &sg };
    OK(vkQueueSubmit2(q, 1, &s2, fe));
    VkSemaphoreSignalInfo ss = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, .semaphore = sm, .value = 0x100000006ull }; OK(vkSignalSemaphore(dev, &ss));
    uint64_t goal = 0x100000009ull, val = 0; VkSemaphoreWaitInfo wi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &sm, .pValues = &goal }; OK(vkWaitSemaphores(dev, &wi, ~0ull));
    OK(vkGetSemaphoreCounterValue(dev, sm, &val)); printf("mốc thời gian: %llx\n", (unsigned long long)val);
    OK(vkWaitForFences(dev, 1, &fe, 1, ~0ull)); SHOW("fence đã báo", vkGetFenceStatus(dev, fe)); OK(vkQueueWaitIdle(q));
    printf("băm ảnh: %016llx, mip: %016llx, điểm giữa %08x, góc %08x, fill %08x\n", (unsigned long long)hash(px, S * S * 4), (unsigned long long)hash(px + S * S, S * S), px[S / 2 * S + S / 2], px[0], px[S * S + 15000]);
    uint64_t seen[2] = { 0 }; OK(vkGetQueryPoolResults(dev, qp, 0, 2, sizeof(seen), seen, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT)); printf("che khuất: %llu %llu\n", (unsigned long long)seen[0], (unsigned long long)seen[1]); // 8 tham số
    VkEventCreateInfo ei = { .sType = VK_STRUCTURE_TYPE_EVENT_CREATE_INFO }; VkEvent ev; OK(vkCreateEvent(dev, &ei, NULL, &ev)); SHOW("event trước", vkGetEventStatus(dev, ev)); vkSetEvent(dev, ev); SHOW("event sau", vkGetEventStatus(dev, ev));

    vkDestroyEvent(dev, ev, NULL); vkDestroySemaphore(dev, sm, NULL); vkDestroyFence(dev, fe, NULL); vkDestroyQueryPool(dev, qp, NULL); vkDestroyCommandPool(dev, pool, NULL); vkDestroyPipeline(dev, pipe, NULL); vkDestroyPipelineCache(dev, pc, NULL);
    vkDestroyShaderModule(dev, st[0].module, NULL); vkDestroyShaderModule(dev, st[1].module, NULL); vkDestroyPipelineLayout(dev, lay, NULL); vkDestroyBuffer(dev, buf, NULL); vkFreeMemory(dev, bm, NULL); vkDestroyImageView(dev, iv, NULL); vkDestroyImage(dev, img, NULL); vkFreeMemory(dev, im, NULL);

    // hai device cùng lúc, rồi bỏ cái đầu: con trỏ hàm lấy từ instance phải tới đúng device
#define X(n) PFN_##n i_##n = (PFN_##n)vkGetInstanceProcAddr(inst, #n);
    X(vkGetDeviceQueue) X(vkCreateFence) X(vkQueueSubmit) X(vkWaitForFences) X(vkResetFences) X(vkDestroyFence) X(vkDestroyDevice)
#undef X
    VkDevice two[2] = { dev }; VkQueue tq[2] = { q }; VkFence tf[2]; OK(vkCreateDevice(gpu, &di, NULL, &two[1])); i_vkGetDeviceQueue(two[1], 0, 0, &tq[1]); VkSubmitInfo none = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO };
    for (int k = 0; k < 2; k++) { OK(i_vkCreateFence(two[k], &fi, NULL, &tf[k])); OK(i_vkQueueSubmit(tq[k], 1, &none, tf[k])); SHOW("device thứ hai", i_vkWaitForFences(two[k], 1, &tf[k], 1, ~0ull)); }
    OK(vkQueueSubmit(q, 0, NULL, 0));
    i_vkDestroyFence(dev, tf[0], NULL); vkDestroyDevice(dev, NULL);
    OK(i_vkResetFences(two[1], 1, &tf[1])); OK(i_vkQueueSubmit(tq[1], 1, &none, tf[1])); SHOW("sau khi bỏ device đầu", i_vkWaitForFences(two[1], 1, &tf[1], 1, ~0ull));
    i_vkDestroyFence(two[1], tf[1], NULL); i_vkDestroyDevice(two[1], NULL); vkDestroyInstance(inst, NULL);
    puts("xong");
    return 0;
}
