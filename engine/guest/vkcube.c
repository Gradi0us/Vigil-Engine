// Khối lập phương quay bằng Vulkan thuần trên cửa sổ Win32, có chiều sâu và ánh sáng.
// vkcube.exe [số khung] [--resize]: hết số khung thì tự thoát; --resize đổi cỡ cửa sổ giữa chừng để thử dựng lại swapchain.
// Dịch: x86_64-w64-mingw32-gcc -O2 -static -mwindows -idirafter /usr/include vkcube.c
#define WIN32_LEAN_AND_MEAN
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include <vulkan/vulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// GLSL gốc của hai shader, dịch bằng glslangValidator rồi spirv-opt -O:
// #version 450
// layout(push_constant) uniform P { mat4 mvp; mat4 turn; } p;
// layout(location=0) in vec3 at; layout(location=1) in vec3 normal; layout(location=2) in vec3 color;
// layout(location=0) out vec3 n; layout(location=1) out vec3 c; layout(location=2) out vec2 uv;
// void main() { gl_Position = p.mvp * vec4(at, 1); n = mat3(p.turn) * normal; c = color; uv = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1 & 1); }
// #version 450
// layout(location=0) in vec3 n; layout(location=1) in vec3 c; layout(location=2) in vec2 uv;
// layout(location=0) out vec4 o;
// void main() {
//     vec3 light = normalize(vec3(0.4, -0.8, -0.6));
//     float d = max(dot(normalize(n), light), 0.0);
//     vec2 e = min(uv, 1.0 - uv);
//     float edge = smoothstep(0.02, 0.04, min(e.x, e.y));
//     o = vec4(mix(vec3(1), c * (0.25 + 0.85 * d), edge), 1);
// }
static const uint32_t vs_code[] = {
    0x7230203,0x10000,0x8000b,0x43,0x0,0x20011,0x1,0x6000b,0x1,0x4c534c47,0x6474732e,0x3035342e,0x0,0x3000e,
    0x0,0x1,0xd000f,0x0,0x4,0x6e69616d,0x0,0xd,0x19,0x24,0x30,0x33,0x34,0x38,
    0x3a,0x30047,0xb,0x2,0x50048,0xb,0x0,0xb,0x0,0x50048,0xb,0x1,0xb,0x1,
    0x50048,0xb,0x2,0xb,0x3,0x50048,0xb,0x3,0xb,0x4,0x30047,0x11,0x2,0x40048,
    0x11,0x0,0x5,0x50048,0x11,0x0,0x7,0x10,0x50048,0x11,0x0,0x23,0x0,0x40048,
    0x11,0x1,0x5,0x50048,0x11,0x1,0x7,0x10,0x50048,0x11,0x1,0x23,0x40,0x40047,
    0x19,0x1e,0x0,0x40047,0x24,0x1e,0x0,0x40047,0x30,0x1e,0x1,0x40047,0x33,0x1e,
    0x1,0x40047,0x34,0x1e,0x2,0x40047,0x38,0x1e,0x2,0x40047,0x3a,0xb,0x2a,0x20013,
    0x2,0x30021,0x3,0x2,0x30016,0x6,0x20,0x40017,0x7,0x6,0x4,0x40015,0x8,0x20,
    0x0,0x4002b,0x8,0x9,0x1,0x4001c,0xa,0x6,0x9,0x6001e,0xb,0x7,0x6,0xa,
    0xa,0x40020,0xc,0x3,0xb,0x4003b,0xc,0xd,0x3,0x40015,0xe,0x20,0x1,0x4002b,
    0xe,0xf,0x0,0x40018,0x10,0x7,0x4,0x4001e,0x11,0x10,0x10,0x40020,0x12,0x9,
    0x11,0x4003b,0x12,0x13,0x9,0x40020,0x14,0x9,0x10,0x40017,0x17,0x6,0x3,0x40020,
    0x18,0x1,0x17,0x4003b,0x18,0x19,0x1,0x4002b,0x6,0x1b,0x3f800000,0x40020,0x21,0x3,
    0x7,0x40020,0x23,0x3,0x17,0x4003b,0x23,0x24,0x3,0x4002b,0xe,0x25,0x1,0x40018,
    0x28,0x17,0x3,0x4003b,0x18,0x30,0x1,0x4003b,0x23,0x33,0x3,0x4003b,0x18,0x34,
    0x1,0x40017,0x36,0x6,0x2,0x40020,0x37,0x3,0x36,0x4003b,0x37,0x38,0x3,0x40020,
    0x39,0x1,0xe,0x4003b,0x39,0x3a,0x1,0x50036,0x2,0x4,0x0,0x3,0x200f8,0x5,
    0x50041,0x14,0x15,0x13,0xf,0x4003d,0x10,0x16,0x15,0x4003d,0x17,0x1a,0x19,0x50051,
    0x6,0x1c,0x1a,0x0,0x50051,0x6,0x1d,0x1a,0x1,0x50051,0x6,0x1e,0x1a,0x2,
    0x70050,0x7,0x1f,0x1c,0x1d,0x1e,0x1b,0x50091,0x7,0x20,0x16,0x1f,0x50041,0x21,
    0x22,0xd,0xf,0x3003e,0x22,0x20,0x50041,0x14,0x26,0x13,0x25,0x4003d,0x10,0x27,
    0x26,0x50051,0x7,0x29,0x27,0x0,0x8004f,0x17,0x2a,0x29,0x29,0x0,0x1,0x2,
    0x50051,0x7,0x2b,0x27,0x1,0x8004f,0x17,0x2c,0x2b,0x2b,0x0,0x1,0x2,0x50051,
    0x7,0x2d,0x27,0x2,0x8004f,0x17,0x2e,0x2d,0x2d,0x0,0x1,0x2,0x60050,0x28,
    0x2f,0x2a,0x2c,0x2e,0x4003d,0x17,0x31,0x30,0x50091,0x17,0x32,0x2f,0x31,0x3003e,
    0x24,0x32,0x4003d,0x17,0x35,0x34,0x3003e,0x33,0x35,0x4003d,0xe,0x3b,0x3a,0x500c7,
    0xe,0x3c,0x3b,0x25,0x4006f,0x6,0x3d,0x3c,0x500c3,0xe,0x3f,0x3b,0x25,0x500c7,
    0xe,0x40,0x3f,0x25,0x4006f,0x6,0x41,0x40,0x50050,0x36,0x42,0x3d,0x41,0x3003e,
    0x38,0x42,0x100fd,0x10038,
};
static const uint32_t fs_code[] = {
    0x7230203,0x10000,0x8000b,0x45,0x0,0x20011,0x1,0x6000b,0x1,0x4c534c47,0x6474732e,0x3035342e,0x0,0x3000e,
    0x0,0x1,0x9000f,0x4,0x4,0x6e69616d,0x0,0x11,0x1c,0x31,0x33,0x30010,0x4,0x7,
    0x40047,0x11,0x1e,0x0,0x40047,0x1c,0x1e,0x2,0x40047,0x31,0x1e,0x0,0x40047,0x33,
    0x1e,0x1,0x20013,0x2,0x30021,0x3,0x2,0x30016,0x6,0x20,0x40017,0x7,0x6,0x3,
    0x4002b,0x6,0xa,0x3ebe26eb,0x4002b,0x6,0xb,0xbf3e26eb,0x4002b,0x6,0xc,0xbf0e9d30,0x6002c,0x7,
    0xd,0xa,0xb,0xc,0x40020,0x10,0x1,0x7,0x4003b,0x10,0x11,0x1,0x4002b,0x6,
    0x16,0x0,0x40017,0x18,0x6,0x2,0x40020,0x1b,0x1,0x18,0x4003b,0x1b,0x1c,0x1,
    0x4002b,0x6,0x1e,0x3f800000,0x4002b,0x6,0x24,0x3ca3d70a,0x4002b,0x6,0x25,0x3d23d70a,0x40017,0x2f,
    0x6,0x4,0x40020,0x30,0x3,0x2f,0x4003b,0x30,0x31,0x3,0x6002c,0x7,0x32,0x1e,
    0x1e,0x1e,0x4003b,0x10,0x33,0x1,0x4002b,0x6,0x35,0x3e800000,0x4002b,0x6,0x36,0x3f59999a,
    0x5002c,0x18,0x44,0x1e,0x1e,0x50036,0x2,0x4,0x0,0x3,0x200f8,0x5,0x4003d,0x7,
    0x12,0x11,0x6000c,0x7,0x13,0x1,0x45,0x12,0x50094,0x6,0x15,0x13,0xd,0x7000c,
    0x6,0x17,0x1,0x28,0x15,0x16,0x4003d,0x18,0x1d,0x1c,0x50083,0x18,0x21,0x44,
    0x1d,0x7000c,0x18,0x22,0x1,0x25,0x1d,0x21,0x50051,0x6,0x29,0x22,0x0,0x50051,
    0x6,0x2c,0x22,0x1,0x7000c,0x6,0x2d,0x1,0x25,0x29,0x2c,0x8000c,0x6,0x2e,
    0x1,0x31,0x24,0x25,0x2d,0x4003d,0x7,0x34,0x33,0x50085,0x6,0x38,0x36,0x17,
    0x50081,0x6,0x39,0x35,0x38,0x5008e,0x7,0x3a,0x34,0x39,0x60050,0x7,0x3c,0x2e,
    0x2e,0x2e,0x8000c,0x7,0x3d,0x1,0x2e,0x32,0x3a,0x3c,0x50051,0x6,0x3e,0x3d,
    0x0,0x50051,0x6,0x3f,0x3d,0x1,0x50051,0x6,0x40,0x3d,0x2,0x70050,0x2f,0x41,
    0x3e,0x3f,0x40,0x1e,0x3003e,0x31,0x41,0x100fd,0x10038,
};

#define GLOBAL(X) X(vkEnumerateInstanceVersion) X(vkEnumerateInstanceExtensionProperties) X(vkCreateInstance)
#define INSTANCE(X) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkCreateWin32SurfaceKHR) X(vkDestroySurfaceKHR) \
    X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkDestroyInstance) X(vkGetPhysicalDeviceWin32PresentationSupportKHR)
#define DEVICE(X) X(vkGetDeviceQueue) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) X(vkQueueSubmit) X(vkCreateImage) X(vkDestroyImage) \
    X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkAllocateMemory) X(vkFreeMemory) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateRenderPass) X(vkDestroyRenderPass) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) \
    X(vkCmdBindPipeline) X(vkCmdBindVertexBuffers) X(vkCmdPushConstants) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdDraw) X(vkCmdSetLineWidth) X(vkCmdSetDepthBias) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkCreateFence) X(vkDestroyFence) \
    X(vkWaitForFences) X(vkResetFences) X(vkDeviceWaitIdle) X(vkDestroyDevice) X(vkQueueWaitIdle)
#define X(n) static PFN_##n n;
GLOBAL(X) INSTANCE(X) DEVICE(X)
#undef X

static void fail(const char *what, int r) { printf("SAI %s: %d\n", what, r); fflush(stdout); ExitProcess(1); }
#define OK(x) do { VkResult r_ = (x); if (r_) fail(#x, r_); } while (0)

enum { FRAMES = 2 };
static VkPhysicalDevice gpu; static VkDevice dev; static VkQueue queue; static VkSurfaceKHR surface; static uint32_t family;
static VkSwapchainKHR chain; static VkSurfaceFormatKHR fmt; static VkExtent2D size; static uint32_t images;
static VkImage image[8]; static VkImageView view[8]; static VkFramebuffer fb[8]; static VkImage depth; static VkDeviceMemory depth_mem; static VkImageView depth_view;
static VkRenderPass pass; static VkPipelineLayout layout; static VkPipeline pipe;
static VkPhysicalDeviceMemoryProperties mp;

static uint32_t mem_type(uint32_t bits, uint32_t want) { for (uint32_t k = 0; k < mp.memoryTypeCount; k++) if (bits >> k & 1 && (mp.memoryTypes[k].propertyFlags & want) == want) return k; fail("loại nhớ", 0); return 0; }
static VkImageView make_view(VkImage i, VkFormat f, VkImageAspectFlags a) {
    VkImageViewCreateInfo v = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = i, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = f, .subresourceRange = { a, 0, 1, 0, 1 } };
    VkImageView o; OK(vkCreateImageView(dev, &v, NULL, &o)); return o;
}
static void chain_drop(void) {
    vkDeviceWaitIdle(dev);
    for (uint32_t k = 0; k < images; k++) { vkDestroyFramebuffer(dev, fb[k], NULL); vkDestroyImageView(dev, view[k], NULL); }
    if (depth) { vkDestroyImageView(dev, depth_view, NULL); vkDestroyImage(dev, depth, NULL); vkFreeMemory(dev, depth_mem, NULL); }
    images = 0;
}
static int chain_make(void) { // 0: cửa sổ đang thu nhỏ
    VkSurfaceCapabilitiesKHR cap;
    OK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &cap));
    if (!cap.currentExtent.width) return 0;
    chain_drop();
    size = cap.currentExtent;
    VkSwapchainKHR old = chain;
    VkSwapchainCreateInfoKHR s = { .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = surface, .minImageCount = cap.minImageCount + 1, .imageFormat = fmt.format, .imageColorSpace = fmt.colorSpace, .imageExtent = size,
        .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .preTransform = cap.currentTransform, .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = 1, .oldSwapchain = old };
    OK(vkCreateSwapchainKHR(dev, &s, NULL, &chain));
    if (old) vkDestroySwapchainKHR(dev, old, NULL);
    images = 8;
    OK(vkGetSwapchainImagesKHR(dev, chain, &images, image));
    VkImageCreateInfo d = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_D32_SFLOAT, .extent = { size.width, size.height, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT };
    OK(vkCreateImage(dev, &d, NULL, &depth));
    VkMemoryRequirements q; vkGetImageMemoryRequirements(dev, depth, &q);
    VkMemoryAllocateInfo m = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = q.size, .memoryTypeIndex = mem_type(q.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
    OK(vkAllocateMemory(dev, &m, NULL, &depth_mem)); OK(vkBindImageMemory(dev, depth, depth_mem, 0));
    depth_view = make_view(depth, VK_FORMAT_D32_SFLOAT, VK_IMAGE_ASPECT_DEPTH_BIT);
    for (uint32_t k = 0; k < images; k++) {
        view[k] = make_view(image[k], fmt.format, VK_IMAGE_ASPECT_COLOR_BIT);
        VkImageView at[2] = { view[k], depth_view };
        VkFramebufferCreateInfo f = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = pass, .attachmentCount = 2, .pAttachments = at, .width = size.width, .height = size.height, .layers = 1 };
        OK(vkCreateFramebuffer(dev, &f, NULL, &fb[k]));
    }
    return 1;
}
static void pass_make(void) {
    VkAttachmentDescription a[2] = {
        { .format = fmt.format, .samples = 1, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR },
        { .format = VK_FORMAT_D32_SFLOAT, .samples = 1, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL } };
    VkAttachmentReference c = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }, z = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription s = { .colorAttachmentCount = 1, .pColorAttachments = &c, .pDepthStencilAttachment = &z };
    uint32_t both = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    VkSubpassDependency d = { VK_SUBPASS_EXTERNAL, 0, both, both, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, 0 };
    VkRenderPassCreateInfo i = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 2, .pAttachments = a, .subpassCount = 1, .pSubpasses = &s, .dependencyCount = 1, .pDependencies = &d };
    OK(vkCreateRenderPass(dev, &i, NULL, &pass));
}
static VkShaderModule module(const uint32_t *code, size_t n) { VkShaderModuleCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = code }; VkShaderModule m; OK(vkCreateShaderModule(dev, &i, NULL, &m)); return m; }
static void pipe_make(void) {
    VkPushConstantRange r = { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 };
    VkPipelineLayoutCreateInfo l = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .pushConstantRangeCount = 1, .pPushConstantRanges = &r };
    OK(vkCreatePipelineLayout(dev, &l, NULL, &layout));
    VkPipelineShaderStageCreateInfo st[2] = { { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = module(vs_code, sizeof(vs_code)), .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = module(fs_code, sizeof(fs_code)), .pName = "main" } };
    VkVertexInputBindingDescription b = { 0, 36, VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription a[3] = { { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 }, { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12 }, { 2, 0, VK_FORMAT_R32G32B32_SFLOAT, 24 } };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &b, .vertexAttributeDescriptionCount = 3, .pVertexAttributeDescriptions = a };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .depthBiasEnable = 1, .lineWidth = 1 };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1 };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = 1, .depthWriteEnable = 1, .depthCompareOp = VK_COMPARE_OP_LESS };
    VkPipelineColorBlendAttachmentState ca = { .colorWriteMask = 15 };
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &ca };
    VkDynamicState dy[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_LINE_WIDTH };
    VkPipelineDynamicStateCreateInfo dn = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 4, .pDynamicStates = dy };
    VkGraphicsPipelineCreateInfo g = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
        .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &cb, .pDynamicState = &dn, .layout = layout, .renderPass = pass };
    OK(vkCreateGraphicsPipelines(dev, 0, 1, &g, NULL, &pipe));
    vkDestroyShaderModule(dev, st[0].module, NULL); vkDestroyShaderModule(dev, st[1].module, NULL);
}

typedef struct { float m[16]; } Mat; // cột trước
static Mat mul(Mat a, Mat b) { Mat o; for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float v = 0; for (int k = 0; k < 4; k++) v += a.m[k * 4 + r] * b.m[c * 4 + k]; o.m[c * 4 + r] = v; } return o; }
static Mat turn(float a, float b) {
    float ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
    Mat y = { { ca, 0, -sa, 0, 0, 1, 0, 0, sa, 0, ca, 0, 0, 0, 0, 1 } }, x = { { 1, 0, 0, 0, 0, cb, sb, 0, 0, -sb, cb, 0, 0, 0, 0, 1 } };
    return mul(x, y);
}
static void cube(float *o) {
    static const float col[6][3] = { { .95f, .25f, .2f }, { .2f, .75f, .3f }, { .2f, .45f, .95f }, { .95f, .8f, .2f }, { .8f, .3f, .85f }, { .25f, .8f, .85f } };
    for (int f = 0; f < 6; f++) { // hai tam giác mỗi mặt; góc 0 và 3 lặp lại để uv tính được từ số thứ tự đỉnh
        static const int corner[6] = { 0, 1, 2, 1, 2, 3 };
        int ax = f / 2, u = (ax + 1) % 3, v = (ax + 2) % 3; float s = f & 1 ? 1.f : -1.f;
        for (int k = 0; k < 6; k++, o += 9) { o[ax] = s; o[u] = corner[k] & 1 ? 1.f : -1.f; o[v] = corner[k] & 2 ? 1.f : -1.f; o[3] = o[4] = o[5] = 0; o[3 + ax] = s; memcpy(o + 6, col[f], 12); }
    }
}

static int quit;
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DESTROY) { quit = 1; PostQuitMessage(0); return 0; } return DefWindowProcA(w, m, a, b); }
int main(int argc, char **argv) {
    int limit = 0, resize = 0;
    for (int k = 1; k < argc; k++) { if (!strcmp(argv[k], "--resize")) resize = 1; else limit = atoi(argv[k]); }
    HMODULE lib = LoadLibraryA("vulkan-1.dll");
    if (!lib) fail("LoadLibrary vulkan-1.dll", (int)GetLastError());
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)(void *)GetProcAddress(lib, "vkGetInstanceProcAddr");
#define X(n) if (!(n = (PFN_##n)vkGetInstanceProcAddr(NULL, #n))) fail(#n, 0);
    GLOBAL(X)
#undef X
    if (vkGetInstanceProcAddr(NULL, "vkCreateDevice")) fail("vkGetInstanceProcAddr(NULL, vkCreateDevice) phải là NULL", 0);
    uint32_t ver, n = 0; vkEnumerateInstanceVersion(&ver);
    vkEnumerateInstanceExtensionProperties(NULL, &n, NULL);
    printf("Vulkan %u.%u.%u, %u phần mở rộng của instance\n", ver >> 22, ver >> 12 & 0x3ff, ver & 0xfff, n);
    const char *ie[] = { "VK_KHR_surface", "VK_KHR_win32_surface" }, *de[] = { "VK_KHR_swapchain" };
    VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "vkcube", .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app, .enabledExtensionCount = 2, .ppEnabledExtensionNames = ie };
    VkInstance inst; OK(vkCreateInstance(&ii, NULL, &inst));
#define X(n) if (!(n = (PFN_##n)vkGetInstanceProcAddr(inst, #n))) fail(#n, 0);
    INSTANCE(X)
#undef X
    if (vkGetInstanceProcAddr(inst, "vkKhongCoHamNay")) fail("hàm không có thật phải là NULL", 0);
    n = 1; vkEnumeratePhysicalDevices(inst, &n, &gpu); if (!n) fail("không có GPU", 0);
    VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(gpu, &p); vkGetPhysicalDeviceMemoryProperties(gpu, &mp);
    printf("GPU: %s, API %u.%u\n", p.deviceName, p.apiVersion >> 22, p.apiVersion >> 12 & 0x3ff);

    WNDCLASSA wc = { .lpfnWndProc = proc, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "vkcube", .hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW) };
    RegisterClassA(&wc);
    RECT rc = { 0, 0, 640, 480 }; AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, 0);
    HWND win = CreateWindowA("vkcube", "Vulkan trong Vigil", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 40, rc.right - rc.left, rc.bottom - rc.top, NULL, NULL, wc.hInstance, NULL);
    if (!win) fail("CreateWindow", (int)GetLastError());
    VkWin32SurfaceCreateInfoKHR wi = { .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, .hinstance = wc.hInstance, .hwnd = win };
    OK(vkCreateWin32SurfaceKHR(inst, &wi, NULL, &surface));
    VkQueueFamilyProperties qf[16]; n = 16; vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, qf);
    for (family = 0; family < n; family++) { VkBool32 can = 0; vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, surface, &can); if (can && qf[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) break; }
    if (family == n) fail("hàng đợi đồ họa", 0);
    float pr = 1; VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &pr };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 1, .ppEnabledExtensionNames = de };
    OK(vkCreateDevice(gpu, &di, NULL, &dev));
#define X(n) if (!(n = (PFN_##n)vkGetDeviceProcAddr(dev, #n))) fail(#n, 0);
    DEVICE(X)
#undef X
    if ((void *)vkGetDeviceProcAddr(dev, "vkCmdDraw") != (void *)GetProcAddress(lib, "vkCmdDraw")) printf("chú ý: vkCmdDraw có hai địa chỉ\n");
    if (vkGetDeviceProcAddr(dev, "vkCmdDrawMeshTasksEXT")) fail("phần mở rộng chưa bật mà vẫn có hàm", 0);
    vkGetDeviceQueue(dev, family, 0, &queue);
    VkSurfaceFormatKHR sf[16]; n = 16; vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &n, sf);
    fmt = sf[0]; for (uint32_t k = 0; k < n; k++) if (sf[k].format == VK_FORMAT_B8G8R8A8_UNORM) fmt = sf[k];
    pass_make(); pipe_make(); chain_make();
    printf("swapchain %ux%u, %u ảnh, định dạng %d\n", size.width, size.height, images, fmt.format);

    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 36 * 36, .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT };
    VkBuffer vb; OK(vkCreateBuffer(dev, &bi, NULL, &vb));
    VkMemoryRequirements mq; vkGetBufferMemoryRequirements(dev, vb, &mq);
    VkMemoryAllocateInfo ma = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mq.size, .memoryTypeIndex = mem_type(mq.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
    VkDeviceMemory vm; OK(vkAllocateMemory(dev, &ma, NULL, &vm)); OK(vkBindBufferMemory(dev, vb, vm, 0));
    float *map; OK(vkMapMemory(dev, vm, 0, VK_WHOLE_SIZE, 0, (void **)&map)); cube(map); vkUnmapMemory(dev, vm);

    VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = family };
    VkCommandPool pool; OK(vkCreateCommandPool(dev, &pi, NULL, &pool));
    VkCommandBuffer cb[FRAMES]; VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = FRAMES };
    OK(vkAllocateCommandBuffers(dev, &ai, cb));
    VkSemaphore got[FRAMES], drawn[FRAMES]; VkFence busy[FRAMES];
    for (int k = 0; k < FRAMES; k++) {
        VkSemaphoreCreateInfo s = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO }; VkFenceCreateInfo f = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
        OK(vkCreateSemaphore(dev, &s, NULL, &got[k])); OK(vkCreateSemaphore(dev, &s, NULL, &drawn[k])); OK(vkCreateFence(dev, &f, NULL, &busy[k]));
    }
    LARGE_INTEGER t0, t1, hz; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&t0);
    int frame = 0, rebuilt = 0;
    while (!quit && (!limit || frame < limit)) {
        MSG msg; while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        if (quit) break;
        if (resize && frame == limit / 2) { resize = 0; SetWindowPos(win, NULL, 0, 0, 860, 620, SWP_NOMOVE | SWP_NOZORDER); }
        int k = frame % FRAMES; uint32_t i;
        OK(vkWaitForFences(dev, 1, &busy[k], 1, ~0ull));
        VkResult r = vkAcquireNextImageKHR(dev, chain, ~0ull, got[k], 0, &i);
        if (r == VK_ERROR_OUT_OF_DATE_KHR) { rebuilt++; if (!chain_make()) Sleep(10); continue; }
        if (r != VK_SUBOPTIMAL_KHR) OK(r);
        OK(vkResetFences(dev, 1, &busy[k]));
        VkCommandBufferBeginInfo b = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        OK(vkBeginCommandBuffer(cb[k], &b));
        VkClearValue cl[2] = { { .color.float32 = { .06f, .08f, .12f, 1 } }, { .depthStencil = { 1, 0 } } };
        VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = pass, .framebuffer = fb[i], .renderArea = { { 0, 0 }, size }, .clearValueCount = 2, .pClearValues = cl };
        vkCmdBeginRenderPass(cb[k], &rb, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cb[k], VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        VkViewport vp = { 0, 0, (float)size.width, (float)size.height, 0, 1 }; VkRect2D sc = { { 0, 0 }, size };
        vkCmdSetViewport(cb[k], 0, 1, &vp); vkCmdSetScissor(cb[k], 0, 1, &sc);
        vkCmdSetLineWidth(cb[k], 1.0f); vkCmdSetDepthBias(cb[k], 0.0f, 0.0f, 0.0f);
        VkDeviceSize zero = 0; vkCmdBindVertexBuffers(cb[k], 0, 1, &vb, &zero);
        float as = (float)size.width / (float)size.height, f = 2.0f;
        for (int one = 0; one < 2; one++) { // hai khối đè nhau, để chiều sâu sai là thấy ngay
            struct { Mat mvp, t; } pc; pc.t = turn((float)frame * 0.03f + 0.6f, one ? -0.5f : 0.5f + (float)frame * 0.011f);
            Mat move = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, one ? 1.1f : -0.6f, one ? 0.5f : -0.1f, one ? 6.2f : 5.0f, 1 } };
            Mat proj = { { f / as, 0, 0, 0, 0, f, 0, 0, 0, 0, 100 / 99.f, 1, 0, 0, -100 / 99.f, 0 } };
            pc.mvp = mul(proj, mul(move, pc.t));
            vkCmdPushConstants(cb[k], layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
            vkCmdDraw(cb[k], 36, 1, 0, 0);
        }
        vkCmdEndRenderPass(cb[k]);
        OK(vkEndCommandBuffer(cb[k]));
        VkPipelineStageFlags at = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo s = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &got[k], .pWaitDstStageMask = &at, .commandBufferCount = 1, .pCommandBuffers = &cb[k], .signalSemaphoreCount = 1, .pSignalSemaphores = &drawn[k] };
        OK(vkQueueSubmit(queue, 1, &s, busy[k]));
        VkPresentInfoKHR pp = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &drawn[k], .swapchainCount = 1, .pSwapchains = &chain, .pImageIndices = &i };
        r = vkQueuePresentKHR(queue, &pp);
        frame++;
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) { rebuilt++; chain_make(); } else OK(r);
    }
    QueryPerformanceCounter(&t1);
    OK(vkQueueWaitIdle(queue));
    chain_drop(); vkDestroySwapchainKHR(dev, chain, NULL);
    for (int k = 0; k < FRAMES; k++) { vkDestroySemaphore(dev, got[k], NULL); vkDestroySemaphore(dev, drawn[k], NULL); vkDestroyFence(dev, busy[k], NULL); }
    vkDestroyCommandPool(dev, pool, NULL); vkDestroyBuffer(dev, vb, NULL); vkFreeMemory(dev, vm, NULL);
    vkDestroyPipeline(dev, pipe, NULL); vkDestroyPipelineLayout(dev, layout, NULL); vkDestroyRenderPass(dev, pass, NULL);
    vkDestroyDevice(dev, NULL); vkDestroySurfaceKHR(inst, surface, NULL); vkDestroyInstance(inst, NULL);
    double sec = (double)(t1.QuadPart - t0.QuadPart) / (double)hz.QuadPart;
    printf("đạt: %d khung, %.1f khung mỗi giây, dựng lại swapchain %d lần\n", frame, frame / sec, rebuilt);
    return 0;
}
