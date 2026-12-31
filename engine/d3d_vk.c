// Thiết bị Vulkan dùng chung cho mọi lớp Direct3D: mở driver, cấp bộ nhớ GPU, bảng định dạng, đưa ảnh ra cửa sổ.
#define _GNU_SOURCE
#include "d3d_bc.h"
#include "d3d_vram.h"
#include "d3d_vrs.h"
#include "gpu_compile_stats.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "chen_khung.h"
#include "bo_nho.h"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <sys/stat.h>
#include <math.h>
#include <stddef.h>

#include <time.h>
#include <unistd.h>

#define LEN(a) (sizeof(a) / sizeof(*(a)))
enum { DXGI_STATUS_OCCLUDED = 0x087A0001 };
bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c
void swap_notify(Swap *s, void (*fn)(void *), void *who); // fn được gọi mỗi khi một khung đã lên màn hình, trên luồng trình
u64 dvk_memory_used(void);                             // cho QueryVideoMemoryInfo
void d3d9_swizzle(u32 d3dfmt, u8 out[4]);              // cách trải kênh của D3DFORMAT mà VkFormat không nói hết (L8, A8L8, X1R5G5B5...)

static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }

// Chương trình có thể đã đổi cách làm tròn; driver phải chạy ở kiểu mặc định
static inline u64 fp_enter(void) {
#ifdef __aarch64__
    u64 v;
    __asm__ volatile("mrs %0, fpcr" : "=r"(v));
    if (__builtin_expect(v != 0, 0)) __asm__ volatile("msr fpcr, xzr");
    return v;
#elif defined(__x86_64__)
    u32 v = __builtin_ia32_stmxcsr();
    if (__builtin_expect((v & 0xffc0) != 0x1f80, 0)) { __builtin_ia32_ldmxcsr(0x1f80); return v; }
    return 0;
#else
    return 0;
#endif
}
static inline void fp_leave(u64 v) {
    if (__builtin_expect(v == 0, 1)) return;
#ifdef __aarch64__
    __asm__ volatile("msr fpcr, %0" :: "r"(v));
#elif defined(__x86_64__)
    __builtin_ia32_ldmxcsr((u32)v);
#endif
}

// ==== mở driver ====
#ifdef __ANDROID__
#define SURFACE_EXT "VK_KHR_android_surface"
#else
#define SURFACE_EXT "VK_EXT_headless_surface"
#endif
#include "picture.h"
void gui_native_picture(void *window, Picture area) __attribute__((weak));
void *gui_native_window(u64 hwnd) __attribute__((weak)); void gui_native_release(void) __attribute__((weak));
bool gui_native_matches(const void *window) __attribute__((weak));

static PFN_vkGetInstanceProcAddr gipa;
static Dev the_dev, *ready;
_Atomic uint64_t vigil_compile[VC_FIELDS];
static _Atomic(const char *) compile_gpu;
const char *vigil_compile_gpu(void) {
    return atomic_load_explicit(&compile_gpu, memory_order_acquire);
}
static pthread_once_t dev_once = PTHREAD_ONCE_INIT;
#include "nhip_man.h"
static PFN_vkGetPastPresentationTimingGOOGLE man_past;
static PFN_vkGetRefreshCycleDurationGOOGLE man_cycle;
static const char *enabled[96]; static u32 enabled_n;
static bool have_surface;

static bool ext_in(const VkExtensionProperties *e, u32 n, const char *name) { for (u32 i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return true; return false; }
bool dev_ext(const Dev *d, const char *name) { (void)d; for (u32 i = 0; i < enabled_n; i++) if (!strcmp(enabled[i], name)) return true; return false; }
static void enable(const char *name) { if (enabled_n < LEN(enabled) && !dev_ext(NULL, name)) enabled[enabled_n++] = name; }

// Mỗi dòng: một struct tính năng, và ô đầu tiên của nó trong f11, f12, f13 của Dev. Các ô trong struct riêng và trong struct gộp nằm cùng thứ tự.
typedef struct { const char *ext; VkStructureType type; u16 n, to; } FeatRow;
#define F11(m) offsetof(Dev, f11.m)
#define F12(m) offsetof(Dev, f12.m)
#define F13(m) offsetof(Dev, f13.m)
#define ST(n) VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_##n##_FEATURES
static const FeatRow rows12[] = { // driver chỉ có 1.1
    { NULL, ST(16BIT_STORAGE), 4, F11(storageBuffer16BitAccess) }, { NULL, ST(MULTIVIEW), 3, F11(multiview) }, { NULL, ST(VARIABLE_POINTERS), 2, F11(variablePointersStorageBuffer) },
    { NULL, ST(SAMPLER_YCBCR_CONVERSION), 1, F11(samplerYcbcrConversion) }, { NULL, ST(SHADER_DRAW_PARAMETERS), 1, F11(shaderDrawParameters) },
    { "VK_KHR_8bit_storage", ST(8BIT_STORAGE), 3, F12(storageBuffer8BitAccess) }, { "VK_KHR_shader_atomic_int64", ST(SHADER_ATOMIC_INT64), 2, F12(shaderBufferInt64Atomics) },
    { "VK_KHR_shader_float16_int8", ST(SHADER_FLOAT16_INT8), 2, F12(shaderFloat16) }, { "VK_EXT_descriptor_indexing", ST(DESCRIPTOR_INDEXING), 20, F12(shaderInputAttachmentArrayDynamicIndexing) },
    { "VK_EXT_scalar_block_layout", ST(SCALAR_BLOCK_LAYOUT), 1, F12(scalarBlockLayout) }, { "VK_KHR_imageless_framebuffer", ST(IMAGELESS_FRAMEBUFFER), 1, F12(imagelessFramebuffer) },
    { "VK_KHR_uniform_buffer_standard_layout", ST(UNIFORM_BUFFER_STANDARD_LAYOUT), 1, F12(uniformBufferStandardLayout) }, { "VK_KHR_shader_subgroup_extended_types", ST(SHADER_SUBGROUP_EXTENDED_TYPES), 1, F12(shaderSubgroupExtendedTypes) },
    { "VK_KHR_separate_depth_stencil_layouts", ST(SEPARATE_DEPTH_STENCIL_LAYOUTS), 1, F12(separateDepthStencilLayouts) }, { "VK_EXT_host_query_reset", ST(HOST_QUERY_RESET), 1, F12(hostQueryReset) },
    { "VK_KHR_timeline_semaphore", ST(TIMELINE_SEMAPHORE), 1, F12(timelineSemaphore) }, { "VK_KHR_buffer_device_address", ST(BUFFER_DEVICE_ADDRESS), 3, F12(bufferDeviceAddress) },
    { "VK_KHR_vulkan_memory_model", ST(VULKAN_MEMORY_MODEL), 3, F12(vulkanMemoryModel) },
};
static const FeatRow rows13[] = { // driver chưa có 1.3
    { "VK_EXT_image_robustness", ST(IMAGE_ROBUSTNESS), 1, F13(robustImageAccess) }, { "VK_EXT_inline_uniform_block", ST(INLINE_UNIFORM_BLOCK), 2, F13(inlineUniformBlock) },
    { "VK_EXT_pipeline_creation_cache_control", ST(PIPELINE_CREATION_CACHE_CONTROL), 1, F13(pipelineCreationCacheControl) }, { "VK_EXT_private_data", ST(PRIVATE_DATA), 1, F13(privateData) },
    { "VK_EXT_shader_demote_to_helper_invocation", ST(SHADER_DEMOTE_TO_HELPER_INVOCATION), 1, F13(shaderDemoteToHelperInvocation) }, { "VK_KHR_shader_terminate_invocation", ST(SHADER_TERMINATE_INVOCATION), 1, F13(shaderTerminateInvocation) },
    { "VK_EXT_subgroup_size_control", ST(SUBGROUP_SIZE_CONTROL), 2, F13(subgroupSizeControl) }, { "VK_KHR_synchronization2", ST(SYNCHRONIZATION_2), 1, F13(synchronization2) },
    { "VK_EXT_texture_compression_astc_hdr", ST(TEXTURE_COMPRESSION_ASTC_HDR), 1, F13(textureCompressionASTC_HDR) }, { "VK_KHR_zero_initialize_workgroup_memory", ST(ZERO_INITIALIZE_WORKGROUP_MEMORY), 1, F13(shaderZeroInitializeWorkgroupMemory) },
    { "VK_KHR_dynamic_rendering", ST(DYNAMIC_RENDERING), 1, F13(dynamicRendering) }, { "VK_KHR_shader_integer_dot_product", ST(SHADER_INTEGER_DOT_PRODUCT), 1, F13(shaderIntegerDotProduct) },
    { "VK_KHR_maintenance4", ST(MAINTENANCE_4), 1, F13(maintenance4) },
    { "VK_EXT_extended_dynamic_state", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT, 1, 0 }, { "VK_EXT_extended_dynamic_state2", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT, 3, 0 },
};
// VK_EXT_map_memory_placed mới hơn vulkan_core.h đang dùng: khai lại đúng số trong bản đăng ký của Khronos
enum { ST_PLACED_FEATURES = 1000272000, ST_PLACED_PROPS = 1000272001, ST_PLACED_INFO = 1000272002, MAP_PLACED_BIT = 1 };
typedef struct { VkStructureType sType; void *pNext; VkDeviceSize align; } PlacedProps; typedef struct { VkStructureType sType; const void *pNext; void *at; } PlacedInfo;
static bool placed_off(void) { const char *e = getenv("VIGIL_VK_PLACED"); return e && *e == '0'; }
// Phần mở rộng thêm cho D3D, ở mọi phiên bản. need: ô nào phải có thì mới bật (mặt nạ bit)
typedef struct { const char *ext; VkStructureType type; u16 n; u32 need; } ExtRow;
enum { X_XFB, X_CLIP, X_BORDER, X_DIVISOR, X_ROBUST2, X_MUTABLE, X_COND, X_DYN3, X_PRIO, X_PAGE, X_PLACED, X_MAINT5, X_GENERATED };
static const ExtRow rows_ext[] = {
    [X_XFB] = { "VK_EXT_transform_feedback", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT, 2, 1 },
    [X_CLIP] = { "VK_EXT_depth_clip_enable", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT, 1, 1 },
    [X_BORDER] = { "VK_EXT_custom_border_color", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT, 2, 3 },
    [X_DIVISOR] = { "VK_EXT_vertex_attribute_divisor", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES_EXT, 2, 1 },
    [X_ROBUST2] = { "VK_EXT_robustness2", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, 3, 0 },
    [X_MUTABLE] = { "VK_EXT_mutable_descriptor_type", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT, 1, 1 },
    [X_COND] = { "VK_EXT_conditional_rendering", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT, 2, 1 },
    [X_DYN3] = { "VK_EXT_extended_dynamic_state3", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, 31, 0 },
    [X_PRIO] = { "VK_EXT_memory_priority", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT, 1, 1 },
    [X_PAGE] = { "VK_EXT_pageable_device_local_memory", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT, 1, 1 },
    [X_PLACED] = { "VK_EXT_map_memory_placed", (VkStructureType)ST_PLACED_FEATURES, 3, 1 }, // chỉ cho chương trình 32 bit. VIGIL_VK_PLACED=0 tắt
    [X_MAINT5] = { "VK_KHR_maintenance5", (VkStructureType)1000470000, 1, 1 },
    [X_GENERATED] = { "VK_EXT_device_generated_commands", (VkStructureType)1000572000, 2, 1 },
    { "VK_EXT_fragment_shader_interlock", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT, 3, 0 },
    { "VK_EXT_mesh_shader", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, 5, 0 },
    { "VK_EXT_primitive_topology_list_restart", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT, 2, 1 },
    { "VK_EXT_non_seamless_cube_map", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NON_SEAMLESS_CUBE_MAP_FEATURES_EXT, 1, 1 },
    { "VK_EXT_line_rasterization", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT, 6, 0 },
    { "VK_EXT_index_type_uint8", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INDEX_TYPE_UINT8_FEATURES_EXT, 1, 1 },
    { "VK_EXT_image_view_min_lod", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_VIEW_MIN_LOD_FEATURES_EXT, 1, 1 },
    { "VK_EXT_image_sliced_view_of_3d", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_SLICED_VIEW_OF_3D_FEATURES_EXT, 1, 1 },
    { "VK_EXT_4444_formats", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_4444_FORMATS_FEATURES_EXT, 2, 1 },
    { "VK_EXT_graphics_pipeline_library", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT, 1, 1 },
    { "VK_EXT_shader_image_atomic_int64", VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_IMAGE_ATOMIC_INT64_FEATURES_EXT, 2, 1 },
};
static const char *const plain_ext[] = { // không có struct tính năng
    "VK_KHR_swapchain", "VK_EXT_shader_stencil_export", "VK_EXT_conservative_rasterization", "VK_EXT_memory_budget", "VK_EXT_sampler_filter_minmax", "VK_EXT_shader_viewport_index_layer", "VK_KHR_draw_indirect_count",
    "VK_KHR_sampler_mirror_clamp_to_edge", "VK_KHR_spirv_1_4", "VK_KHR_shader_float_controls", "VK_KHR_create_renderpass2", "VK_KHR_depth_stencil_resolve", "VK_KHR_image_format_list", "VK_KHR_driver_properties", "VK_KHR_format_feature_flags2",
    "VK_KHR_copy_commands2", "VK_KHR_shader_non_semantic_info", "VK_KHR_pipeline_library", "VK_KHR_portability_subset", "VK_EXT_load_store_op_none", "VK_KHR_load_store_op_none",
};
typedef struct { VkBaseOutStructure head; VkBool32 b[40]; } Feat;
static struct { VkPhysicalDeviceFeatures2 f2; Feat r12[LEN(rows12)], r13[LEN(rows13)], ext[LEN(rows_ext)]; } fe;
static bool ext_on[LEN(rows_ext)];

static void push(void **tail, void *s) { ((VkBaseOutStructure *)*tail)->pNext = s; *tail = s; ((VkBaseOutStructure *)s)->pNext = NULL; }
static u32 bits_of(const Feat *f, u32 n) { u32 m = 0; for (u32 i = 0; i < n && i < 32; i++) m |= (f->b[i] != 0) << i; return m; }

// Driver mới có khi chỉ còn báo tên KHR của phần mở rộng đã được nâng lên (Mali: vertex_attribute_divisor). Struct và số sType giữ nguyên, chỉ đổi tên
static const char *ext_here(const VkExtensionProperties *e, u32 n, const char *name) {
    static char khr[LEN(rows_ext)][64]; static u32 used; char t[64];
    if (ext_in(e, n, name)) return name;
    if (strncmp(name, "VK_EXT_", 7)) return NULL;
    snprintf(t, sizeof t, "VK_KHR_%s", name + 7); if (!ext_in(e, n, t)) return NULL;
    for (u32 i = 0; i < used; i++) if (!strcmp(khr[i], t)) return khr[i];
    return used < LEN(khr) ? strcpy(khr[used++], t) : NULL;
}
static void features_ask(Dev *d, const VkExtensionProperties *e, u32 n) {
    memset(&fe, 0, sizeof(fe));
    fe.f2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    void *tail = &fe.f2;
    if (d->api >= VK_API_VERSION_1_2) { d->f11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES; d->f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES; push(&tail, &d->f11); push(&tail, &d->f12); }
    else for (u32 i = 0; i < LEN(rows12); i++) if (!rows12[i].ext || ext_in(e, n, rows12[i].ext)) { fe.r12[i].head.sType = rows12[i].type; push(&tail, &fe.r12[i]); if (rows12[i].ext) enable(rows12[i].ext); }
    if (d->api >= VK_API_VERSION_1_3) { d->f13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES; push(&tail, &d->f13); }
    else for (u32 i = 0; i < LEN(rows13); i++) if (ext_in(e, n, rows13[i].ext)) { fe.r13[i].head.sType = rows13[i].type; push(&tail, &fe.r13[i]); enable(rows13[i].ext); }
    for (u32 i = 0; i < LEN(rows_ext); i++) if (ext_here(e, n, rows_ext[i].ext)) { fe.ext[i].head.sType = rows_ext[i].type; push(&tail, &fe.ext[i]); }
    d->vkGetPhysicalDeviceFeatures2(d->phys, &fe.f2);

    // Nối lại chuỗi, chỉ giữ thứ sẽ bật
    tail = &fe.f2; fe.f2.pNext = NULL;
    if (d->api >= VK_API_VERSION_1_2) { push(&tail, &d->f11); push(&tail, &d->f12); }
    else {
        for (u32 i = 0; i < LEN(rows12); i++) if (fe.r12[i].head.sType) { push(&tail, &fe.r12[i]); memcpy((u8 *)d + rows12[i].to, fe.r12[i].b, rows12[i].n * 4u); }
        d->f12.descriptorIndexing = d->f12.runtimeDescriptorArray && d->f12.descriptorBindingPartiallyBound && d->f12.shaderSampledImageArrayNonUniformIndexing;
        d->f12.samplerMirrorClampToEdge = ext_in(e, n, "VK_KHR_sampler_mirror_clamp_to_edge"); d->f12.drawIndirectCount = ext_in(e, n, "VK_KHR_draw_indirect_count"); d->f12.samplerFilterMinmax = ext_in(e, n, "VK_EXT_sampler_filter_minmax");
        d->f12.shaderOutputViewportIndex = d->f12.shaderOutputLayer = ext_in(e, n, "VK_EXT_shader_viewport_index_layer");
    }
    if (d->api >= VK_API_VERSION_1_3) push(&tail, &d->f13);
    else for (u32 i = 0; i < LEN(rows13); i++) if (fe.r13[i].head.sType) { push(&tail, &fe.r13[i]); if (rows13[i].to) memcpy((u8 *)d + rows13[i].to, fe.r13[i].b, rows13[i].n * 4u); }
    for (u32 i = 0; i < LEN(rows_ext); i++) {
        Feat *f = &fe.ext[i];
        if (!f->head.sType || (bits_of(f, rows_ext[i].n) & rows_ext[i].need) != rows_ext[i].need || !bits_of(f, rows_ext[i].n)) continue;
        if (i == X_PLACED && (!wow_on || placed_off() || !ext_in(e, n, "VK_KHR_map_memory2"))) continue;
        if (i == X_PLACED) enable("VK_KHR_map_memory2");
        if ((i==X_MAINT5 || i==X_GENERATED) && ((!opt_on(OPT_GPU_INDIRECT) && !(i == X_MAINT5 && opt_on(OPT_GPU_AREA))) || d->api<VK_API_VERSION_1_3)) continue;
        if (i==X_GENERATED && !ext_on[X_MAINT5]) continue;
        if (i == X_PAGE && !ext_on[X_PRIO]) continue; // phần này đòi có memory_priority
        if (!strcmp(rows_ext[i].ext, "VK_EXT_mesh_shader")) f->b[2] = f->b[3] = f->b[4] = 0; // các ô này đòi thêm multiview và shading rate
        if (i == X_ROBUST2 && !fe.f2.features.robustBufferAccess) f->b[0] = 0;
        ext_on[i] = true; push(&tail, f); enable(ext_here(e, n, rows_ext[i].ext));
    }
    for (u32 i = 0; i < LEN(plain_ext); i++) if (ext_in(e, n, plain_ext[i])) enable(plain_ext[i]);
    if (wow_on && !placed_off() && ext_in(e, n, "VK_EXT_external_memory_host")) enable("VK_EXT_external_memory_host"); // bộ nhớ dưới 2 GB cho chương trình 32 bit
    // Thứ chỉ tốn mà D3D không dùng
    fe.f2.features.inheritedQueries = 0;
    const char *no = getenv("VIGIL_VK_NOBC"); if (no && *no == '1') fe.f2.features.textureCompressionBC = 0; // coi như GPU điện thoại không đọc được ảnh BC, để thử đường của d3d_bc.c
    no = getenv("VIGIL_VK_NOASTC"); if (no && *no == '1') { fe.f2.features.textureCompressionASTC_LDR = 0; d->f13.textureCompressionASTC_HDR = 0; }
    no = getenv("VIGIL_VK_NOCLIP"); if (no && *no == '1') fe.f2.features.shaderClipDistance = fe.f2.features.shaderCullDistance = 0; // như Mali, để thử d3d_clip.c
    d->f11.protectedMemory = 0;
    d->f12.bufferDeviceAddressCaptureReplay = d->f12.bufferDeviceAddressMultiDevice = 0;
    for (u32 i = 0; i < LEN(rows12); i++) if (rows12[i].type == ST(BUFFER_DEVICE_ADDRESS)) fe.r12[i].b[1] = fe.r12[i].b[2] = 0;
    d->f = fe.f2.features;
    d->xfb = ext_on[X_XFB]; d->depth_clip = ext_on[X_CLIP]; d->custom_border = ext_on[X_BORDER]; d->vertex_divisor = ext_on[X_DIVISOR];
    d->robust2 = ext_on[X_ROBUST2] && fe.ext[X_ROBUST2].b[0]; d->null_descriptor = ext_on[X_ROBUST2] && fe.ext[X_ROBUST2].b[2];
    d->mutable_desc = ext_on[X_MUTABLE]; d->conditional = ext_on[X_COND]; d->ext_dyn3 = ext_on[X_DYN3]; d->mem_budget = dev_ext(d, "VK_EXT_memory_budget");
    d->fill_modes = d->f.fillModeNonSolid; d->bc = d->f.textureCompressionBC;
}

// Vulkan 1.2 trên một số máy không có VK_KHR_copy_commands2. Các lệnh nội bộ
// không nối pNext. Chuyển từng vùng để giữ nguyên pitch, lớp, mip và layout.
#define COPY_COMMANDS(X) X(CopyBuffer) X(CopyImage) X(CopyBufferToImage) X(CopyImageToBuffer) X(BlitImage) X(ResolveImage)
#define COPY_PTR(name) static PFN_vkCmd##name legacy_##name;
COPY_COMMANDS(COPY_PTR)
#undef COPY_PTR

static VKAPI_ATTR void VKAPI_CALL copy1_CopyBuffer(VkCommandBuffer cmd, const VkCopyBufferInfo2 *i) {
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkBufferCopy2 *r = &i->pRegions[k];
        const VkBufferCopy v = { r->srcOffset, r->dstOffset, r->size };
        legacy_CopyBuffer(cmd, i->srcBuffer, i->dstBuffer, 1, &v);
    }
}
static VKAPI_ATTR void VKAPI_CALL copy1_CopyImage(VkCommandBuffer cmd, const VkCopyImageInfo2 *i) {
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkImageCopy2 *r = &i->pRegions[k];
        const VkImageCopy v = { r->srcSubresource, r->srcOffset, r->dstSubresource, r->dstOffset, r->extent };
        legacy_CopyImage(cmd, i->srcImage, i->srcImageLayout, i->dstImage, i->dstImageLayout, 1, &v);
    }
}
static VKAPI_ATTR void VKAPI_CALL copy1_CopyBufferToImage(VkCommandBuffer cmd, const VkCopyBufferToImageInfo2 *i) {
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkBufferImageCopy2 *r = &i->pRegions[k];
        const VkBufferImageCopy v = { r->bufferOffset, r->bufferRowLength, r->bufferImageHeight, r->imageSubresource, r->imageOffset, r->imageExtent };
        legacy_CopyBufferToImage(cmd, i->srcBuffer, i->dstImage, i->dstImageLayout, 1, &v);
    }
}
static VKAPI_ATTR void VKAPI_CALL copy1_CopyImageToBuffer(VkCommandBuffer cmd, const VkCopyImageToBufferInfo2 *i) {
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkBufferImageCopy2 *r = &i->pRegions[k];
        const VkBufferImageCopy v = { r->bufferOffset, r->bufferRowLength, r->bufferImageHeight, r->imageSubresource, r->imageOffset, r->imageExtent };
        legacy_CopyImageToBuffer(cmd, i->srcImage, i->srcImageLayout, i->dstBuffer, 1, &v);
    }
}
static VKAPI_ATTR void VKAPI_CALL copy1_BlitImage(VkCommandBuffer cmd, const VkBlitImageInfo2 *i) {
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkImageBlit2 *r = &i->pRegions[k];
        const VkImageBlit v = { r->srcSubresource, { r->srcOffsets[0], r->srcOffsets[1] }, r->dstSubresource, { r->dstOffsets[0], r->dstOffsets[1] } };
        legacy_BlitImage(cmd, i->srcImage, i->srcImageLayout, i->dstImage, i->dstImageLayout, 1, &v, i->filter);
    }
}
static VKAPI_ATTR void VKAPI_CALL copy1_ResolveImage(VkCommandBuffer cmd, const VkResolveImageInfo2 *i) {
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkImageResolve2 *r = &i->pRegions[k];
        const VkImageResolve v = { r->srcSubresource, r->srcOffset, r->dstSubresource, r->dstOffset, r->extent };
        legacy_ResolveImage(cmd, i->srcImage, i->srcImageLayout, i->dstImage, i->dstImageLayout, 1, &v);
    }
}

static PFN_vkVoidFunction dev_proc(Dev *d, const char *name) {
    // Trên driver 1.2 chỉ dùng tên KHR khi đã bật phần mở rộng.
    if (d->api < VK_API_VERSION_1_3) {
#define COPY_PROC(op) \
        if (!strcmp(name, "vkCmd" #op "2")) { \
            if (dev_ext(d, "VK_KHR_copy_commands2")) { \
                PFN_vkVoidFunction f = d->vkGetDeviceProcAddr(d->h, "vkCmd" #op "2KHR"); \
                if (f) return f; \
            } \
            legacy_##op = (PFN_vkCmd##op)d->vkGetDeviceProcAddr(d->h, "vkCmd" #op); \
            return legacy_##op ? (PFN_vkVoidFunction)copy1_##op : NULL; \
        }
        COPY_COMMANDS(COPY_PROC)
#undef COPY_PROC
#undef COPY_COMMANDS
    }
    char t[96]; PFN_vkVoidFunction f = d->vkGetDeviceProcAddr(d->h, name);
    for (int i = 0; !f && i < 2; i++) { snprintf(t, sizeof(t), "%s%s", name, i ? "EXT" : "KHR"); f = d->vkGetDeviceProcAddr(d->h, t); }
    return f;
}
static int gpu_rank(VkPhysicalDeviceType t) { return t == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 4 : t == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3 : t == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 2 : t == VK_PHYSICAL_DEVICE_TYPE_CPU ? 1 : 0; }

#include "gpu_vet.inc"

static bool lib_open(void) {
    const char *own = getenv("VIGIL_VULKAN"); void *l = own && *own ? dlopen(own, RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!l) l = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!l) l = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (l) *(void **)&gipa = dlsym(l, "vkGetInstanceProcAddr");
    return gipa != NULL;
}
static bool instance_open(Dev *d) {
    PFN_vkEnumerateInstanceVersion ver = (PFN_vkEnumerateInstanceVersion)gipa(NULL, "vkEnumerateInstanceVersion");
    PFN_vkCreateInstance make = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceExtensionProperties list = (PFN_vkEnumerateInstanceExtensionProperties)gipa(NULL, "vkEnumerateInstanceExtensionProperties");
    u32 v = VK_API_VERSION_1_0, n = 0;
    if (!make || !list || !ver || ver(&v) || v < VK_API_VERSION_1_1) return false;
    list(NULL, &n, NULL);
    VkExtensionProperties *e = calloc(n + 1, sizeof(*e));
    if (!e) return false;
    list(NULL, &n, e);
    static const char *const want[] = { "VK_KHR_surface", SURFACE_EXT, "VK_EXT_debug_utils", "VK_KHR_portability_enumeration" }; const char *names[LEN(want)]; u32 k = 0; bool debug = getenv("VIGIL_VK_DEBUG") != NULL, port = false;
    have_surface = ext_in(e, n, want[0]) && ext_in(e, n, want[1]);
    for (u32 i = 0; i < LEN(want); i++) if (ext_in(e, n, want[i]) && (i >= 2 || have_surface) && (i != 2 || debug)) { names[k++] = want[i]; port |= i == 3; }
    free(e);
    static const char *const layer = "VK_LAYER_KHRONOS_validation";
    VkApplicationInfo a = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pEngineName = "Vigil", .engineVersion = 5, .apiVersion = v < VK_API_VERSION_1_3 ? v : VK_API_VERSION_1_3 };
    VkInstanceCreateInfo i = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .flags = port ? VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR : 0, .pApplicationInfo = &a, .enabledLayerCount = debug, .ppEnabledLayerNames = &layer, .enabledExtensionCount = k, .ppEnabledExtensionNames = names };
    bool unpinned = library_begin();
    VkResult r = make(&i, NULL, &d->inst);
    if (r == VK_ERROR_LAYER_NOT_PRESENT) { i.enabledLayerCount = 0; r = make(&i, NULL, &d->inst); }
    library_end(unpinned);
    if (r) return false;
#define X(n) d->n = (PFN_##n)gipa(d->inst, #n); if (!d->n) return false;
    DVK_INSTANCE(X)
#undef X
    return true;
}
static bool gpu_pick(Dev *d) {
    VkPhysicalDevice all[16]; u32 n = 16; int best = -1;
    VkResult r = d->vkEnumeratePhysicalDevices(d->inst, &n, all);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) return false;
    for (u32 i = 0; i < n; i++) {
        VkPhysicalDeviceProperties2 p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; VkQueueFamilyProperties q[16]; u32 qn = 16, k;
        d->vkGetPhysicalDeviceProperties2(all[i], &p);
        d->vkGetPhysicalDeviceQueueFamilyProperties(all[i], &qn, q);
        for (k = 0; k < qn; k++) if ((q[k].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) break;
        const int rank = gpu_rank(p.properties.deviceType);
        if (k == qn || p.properties.apiVersion < VK_API_VERSION_1_1 || rank <= best) continue;
        best = rank; d->phys = all[i]; d->family = k; d->props = p.properties;
    }
    if (best < 0) return false;
    d->api = d->props.apiVersion < VK_API_VERSION_1_3 ? d->props.apiVersion & ~0xfffu : VK_API_VERSION_1_3;
    const char *low = getenv("VIGIL_VK_LEVEL"); // "1.1", "1.2": coi driver như bản cũ, để thử đường dùng phần mở rộng
    if (low && !strcmp(low, "1.1")) d->api = VK_API_VERSION_1_1; else if (low && !strcmp(low, "1.2") && d->api > VK_API_VERSION_1_2) d->api = VK_API_VERSION_1_2;
    d->props12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES;
    VkPhysicalDeviceProperties2 p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = d->api >= VK_API_VERSION_1_2 ? &d->props12 : NULL };
    d->vkGetPhysicalDeviceProperties2(d->phys, &p);
    d->props12.pNext = NULL;
    if (d->api < VK_API_VERSION_1_2) { // driver 1.1: các giới hạn này nằm ở struct riêng, cùng thứ tự ô
        VkPhysicalDeviceFloatControlsProperties fc = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES }; VkPhysicalDeviceDescriptorIndexingProperties di = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES, .pNext = &fc }; p.pNext = &di; d->vkGetPhysicalDeviceProperties2(d->phys, &p);
        const size_t a0 = offsetof(VkPhysicalDeviceDescriptorIndexingProperties, maxUpdateAfterBindDescriptorsInAllPools), b0 = offsetof(VkPhysicalDeviceFloatControlsProperties, denormBehaviorIndependence);
        memcpy(&d->props12.maxUpdateAfterBindDescriptorsInAllPools, (u8 *)&di + a0, offsetof(VkPhysicalDeviceDescriptorIndexingProperties, maxDescriptorSetUpdateAfterBindInputAttachments) + 4 - a0); memcpy(&d->props12.denormBehaviorIndependence, (u8 *)&fc + b0, offsetof(VkPhysicalDeviceFloatControlsProperties, shaderRoundingModeRTZFloat64) + 4 - b0);
    }
    VkPhysicalDeviceMemoryProperties2 m = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
    d->vkGetPhysicalDeviceMemoryProperties2(d->phys, &m);
    d->mem = m.memoryProperties;
    u64 most = 0;
    for (u32 i = 0; i < d->mem.memoryHeapCount; i++) if (d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT && d->mem.memoryHeaps[i].size > most) most = d->mem.memoryHeaps[i].size;
    d->gpu_memory_mb = (int)(most >> 20);
    snprintf(d->name, sizeof(d->name), "%s", d->props.deviceName);
    return true;
}
static void formats_patch(Dev *d);
static void cache_open(Dev *d);
static PFN_vkSetDeviceMemoryPriorityEXT set_priority; static bool have_priority; static u64 mem_trimmer(int level, void *who); static void vk_shrink(int level); static bool low_wanted; static _Atomic u64 low_held; static u64 host_align; static PFN_vkGetMemoryHostPointerPropertiesEXT host_types;
void dvk_low_maps(void) { low_wanted = wow_on; } // Direct3D 12 giữ vùng Map suốt đời tài nguyên: chương trình 32 bit phải thấy được chính vùng đó
static PFN_vkMapMemory2KHR map_at; static u64 map_align;
// Hàm thêm của tệp này, chưa có trong d3d.h
bool dev_queue(Dev *d, int kind, VkQueue *q, u32 *family, pthread_mutex_t **mu); void dvk_memory_stats(u64 out[8]); bool dvk_memory_budget(Dev *d, u64 *budget, u64 *usage); void dvk_memory_tick(Dev *d); void gpu_priority(GpuMem *m, float p);
// Hàng đợi thêm cho Direct3D 12: 1 là compute chạy song song, 2 là chép. Ưu tiên họ riêng, rồi tới hàng đợi thứ hai của họ chính. Không có thì lớp trên dồn hết vào hàng đợi đồ hoạ.
static struct { VkQueue q; u32 family, index; bool on; pthread_mutex_t *mu; pthread_mutex_t own; } side_q[3];
#include "nap.inc"
static u32 queues_plan(Dev *d, VkDeviceQueueCreateInfo *q, const float *prio) {
    VkQueueFamilyProperties f[16]; u32 n = 16, take[16] = { 0 }, c = 0; d->vkGetPhysicalDeviceQueueFamilyProperties(d->phys, &n, f); take[d->family] = 1; const char *e = getenv("VIGIL_VK_ONE_QUEUE");
    for (int k = 1; k < 3 && !(e && *e == '1'); k++) {
        const VkQueueFlags want = k == 1 ? VK_QUEUE_COMPUTE_BIT : VK_QUEUE_TRANSFER_BIT, avoid = k == 1 ? VK_QUEUE_GRAPHICS_BIT : VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT; int pick = -1;
        for (u32 i = 0; i < n && pick < 0; i++) { const VkExtent3D g = f[i].minImageTransferGranularity; if (f[i].queueFlags & want && !(f[i].queueFlags & avoid) && take[i] < f[i].queueCount && g.width == 1 && g.height == 1 && g.depth == 1) pick = (int)i; }
        if (pick < 0 && take[d->family] < f[d->family].queueCount) pick = (int)d->family;
        if (pick >= 0 && take[pick] < 4) { side_q[k].on = true; side_q[k].family = (u32)pick; side_q[k].index = take[pick]++; }
    }
    if (atomic_load(&ram_stats) || opt_on(OPT_GPU_SMOOTH)) {
        u32 bits = f[d->family].timestampValidBits;
        pthread_mutex_lock(&loads.mu);
        loads.mask = bits ? UINT64_MAX >> (64-bits) : 0;
        pthread_mutex_unlock(&loads.mu);
    }
    for (u32 i = 0; i < n; i++) if (take[i]) q[c++] = (VkDeviceQueueCreateInfo){ .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = i, .queueCount = take[i], .pQueuePriorities = prio };
    return c;
}
bool dev_queue(Dev *d, int kind, VkQueue *q, u32 *family, pthread_mutex_t **mu) {
    if (kind == 0) { *q = d->queue; *family = d->family; *mu = &d->queue_mu; return true; }
    if (kind < 0 || kind > 2 || !side_q[kind].on) return false;
    *q = side_q[kind].q; *family = side_q[kind].family; *mu = side_q[kind].mu; return true;
}
static pthread_mutex_t mem_mu = PTHREAD_MUTEX_INITIALIZER; // canh sổ bộ nhớ GPU
// Driver tự khai từng khối GPU nó giữ và giữ cho loại đối tượng nào (VK_EXT_device_memory_report). Chỉ bật khi in thống kê.
static _Atomic i64 drv_mem[64], drv_num[64]; static bool drv_on;
// Máy không có báo cáo byte của driver vẫn đếm được kho lệnh và pipeline.
static PFN_vkCreateCommandPool make_pool;
static PFN_vkDestroyCommandPool drop_pool;
static PFN_vkCreateGraphicsPipelines make_graphics;
static PFN_vkCreateComputePipelines make_compute;
static PFN_vkDestroyPipeline drop_pipeline;
static VKAPI_ATTR VkResult VKAPI_CALL count_pool(VkDevice d, const VkCommandPoolCreateInfo *i, const VkAllocationCallbacks *a, VkCommandPool *p) {
    VkResult r = make_pool(d, i, a, p);
    if (!r) ram_note(LOG_POOLS, 1);
    return r;
}
static VKAPI_ATTR void VKAPI_CALL uncount_pool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) {
    drop_pool(d, p, a);
    if (p) ram_note(LOG_POOLS, -1);
}
static VKAPI_ATTR VkResult VKAPI_CALL count_graphics(VkDevice d, VkPipelineCache c, u32 n, const VkGraphicsPipelineCreateInfo *i, const VkAllocationCallbacks *a, VkPipeline *p) {
    u64 start = now_ns();
    VkResult r = make_graphics(d, c, n, i, a, p);
    u64 elapsed = now_ns() - start;
    compile_add(VC_NS, elapsed);
    compile_add(r == VK_SUCCESS ? VC_BUILT : VC_FAILURES, n);
    if (fl_on()) { fl_add(CPU_FRAMELOG_PIPE, elapsed); if (!r) fl_add(CPU_FRAMELOG_PIPES, n); }
    atomic_fetch_add(&loads.build,elapsed);
    if (!r) atomic_fetch_add(&loads.pipes,n);
    for (u32 k = 0; k < n; k++) if (p[k]) ram_note(LOG_PIPES, 1);
    return r;
}
static VKAPI_ATTR VkResult VKAPI_CALL count_compute(VkDevice d, VkPipelineCache c, u32 n, const VkComputePipelineCreateInfo *i, const VkAllocationCallbacks *a, VkPipeline *p) {
    u64 start = now_ns();
    VkResult r = make_compute(d, c, n, i, a, p);
    u64 elapsed = now_ns() - start;
    compile_add(VC_NS, elapsed);
    compile_add(r == VK_SUCCESS ? VC_BUILT : VC_FAILURES, n);
    if (fl_on()) { fl_add(CPU_FRAMELOG_PIPE, elapsed); if (!r) fl_add(CPU_FRAMELOG_PIPES, n); }
    atomic_fetch_add(&loads.build,elapsed);
    if (!r) atomic_fetch_add(&loads.pipes,n);
    for (u32 k = 0; k < n; k++) if (p[k]) ram_note(LOG_PIPES, 1);
    return r;
}
static VKAPI_ATTR void VKAPI_CALL uncount_pipeline(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a) {
    drop_pipeline(d, p, a);
    if (p) ram_note(LOG_PIPES, -1);
}
static void driver_bytes(u32 k, i64 n) {
    if (k == VK_OBJECT_TYPE_COMMAND_BUFFER || k == VK_OBJECT_TYPE_COMMAND_POOL) ram_note(LOG_CMD, n);
    if (k == VK_OBJECT_TYPE_PIPELINE) ram_note(LOG_PIPE, n);
}
static VKAPI_ATTR void VKAPI_CALL drv_note(const VkDeviceMemoryReportCallbackDataEXT *r, void *u) {
    const u32 k = (u32)r->objectType < 63 ? (u32)r->objectType : 63; const bool add = r->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_ALLOCATE_EXT, sub = r->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_FREE_EXT;
    // lúc trả, driver chỉ chắc chắn đưa mã khối: nhớ cỡ và loại theo mã
    (void)u; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static struct Seen { struct Seen *next; u64 id, n; u32 k; } *tab[4096];
    if (!add && !sub) return;
    pthread_mutex_lock(&mu); struct Seen **q = &tab[r->memoryObjectId * 0x9E3779B97F4A7C15ull >> 52], *s; while (*q && (*q)->id != r->memoryObjectId) q = &(*q)->next;
    if (add && !*q && (s = malloc(sizeof *s))) { *s = (struct Seen){ NULL, r->memoryObjectId, r->size, k }; *q = s; atomic_fetch_add(&drv_mem[k], (i64)s->n); atomic_fetch_add(&drv_num[k], 1); driver_bytes(k, (i64)s->n); }
    else if (sub && (s = *q)) { *q = s->next; atomic_fetch_sub(&drv_mem[s->k], (i64)s->n); atomic_fetch_sub(&drv_num[s->k], 1); driver_bytes(s->k, -(i64)s->n); free(s); }
    pthread_mutex_unlock(&mu);
}
static void who_report(FILE *f);
void dvk_driver_report(FILE *f) {
    if (vigil_compile_gpu()) {
        fprintf(f, "GPU compile built=%llu driver_us=%llu failed=%llu hits=%llu misses=%llu reuse=%llu demand=%llu demand_us=%llu queue_peak=%llu workers=%llu spv_us=%llu\n",
            (unsigned long long)vigil_compile[VC_BUILT], (unsigned long long)vigil_compile[VC_NS]/1000,
            (unsigned long long)vigil_compile[VC_FAILURES], (unsigned long long)vigil_compile[VC_HITS],
            (unsigned long long)vigil_compile[VC_MISSES], (unsigned long long)vigil_compile[VC_REUSED],
            (unsigned long long)vigil_compile[VC_DEMAND], (unsigned long long)vigil_compile[VC_DEMAND_NS]/1000,
            (unsigned long long)vigil_compile[VC_QUEUE_PEAK], (unsigned long long)vigil_compile[VC_THREADS],
            (unsigned long long)vigil_compile[VC_SPV_NS]/1000);
    }
    static const char *const nm[] = { "không rõ", "instance", "máy", "thiết bị", "hàng đợi", "semaphore", "command buffer", "fence", "bộ nhớ engine xin", "buffer", "ảnh", "event", "query pool", "buffer view", "image view", "shader module", "pipeline cache", "pipeline layout", "render pass", "pipeline", "set layout", "sampler", "descriptor pool", "descriptor set", "framebuffer", "command pool" };
    if (!drv_on) return;
    fprintf(f, "  driver GPU khai:"); for (u32 k = 0; k < 64; k++) if (atomic_load(&drv_num[k])) { if (k < LEN(nm)) fprintf(f, " %s", nm[k]); else fprintf(f, " loại %u", k); fprintf(f, " %.1f (%lld);", (double)atomic_load(&drv_mem[k]) / 1048576.0, (long long)atomic_load(&drv_num[k])); }
    fprintf(f, " (MB, số khối)\n"); who_report(f);
}
// Khối đang sống xếp theo loại và cỡ: biết ngay chương trình xin gì mà tốn. Chỉ ghi khi in thống kê, canh bằng mem_mu.
static struct { u64 size; int n; u8 ram, kind; } who[1024];
// Theo mảnh thật của bộ cấp phát, kể cả scratch và bản BC. Không phụ thuộc tiện ích báo RAM của driver.
typedef struct { i64 n, bytes; } MemBin;
static MemBin mem_bins[4][4];
static void bin_note(int label, int kind, u64 bytes, int sign) {
    if (label != LOG_BUF && label != LOG_UP) return;
    unsigned b = bytes<=65536 ? 0 : bytes<=1048576 ? 1 : bytes<=16777216 ? 2 : 3;
    MemBin *p=&mem_bins[kind&3][b];
    p->n+=sign;
    p->bytes+=sign*(i64)bytes;
}
void dvk_buffer_report(FILE *out) {
    MemBin snap[4][4];
    if (pthread_mutex_trylock(&mem_mu)) return;
    memcpy(snap,mem_bins,sizeof snap);
    pthread_mutex_unlock(&mem_mu);
    const char *types[]={"GPU","UPLOAD","READBACK","LIVE"};
    const char *sizes[]={"<=64KiB","64KiB-1MiB","1-16MiB",">16MiB"};
    for (int t=0;t<4;t++) for (int b=0;b<4;b++) if (snap[t][b].n)
        fprintf(out,"RAM VK buffer=%s size=%s n=%lld bytes=%lld\n",types[t],sizes[b],
            (long long)snap[t][b].n,(long long)snap[t][b].bytes);
}
static void who_note(u8 ram, u8 kind, u64 size, int add) {
    if (!drv_on) return;
    for (u32 i = (u32)((size * 4 + ram) * 0x9E3779B97F4A7C15ull >> 54), k = 0; k < LEN(who); k++, i = (i + 1) % LEN(who)) {
        if (who[i].size && (who[i].size != size || who[i].ram != ram || who[i].kind != kind)) continue;
        who[i].size = size; who[i].ram = ram; who[i].kind = kind; who[i].n += add; return;
    }
}
static void who_report(FILE *f) {
    static const char *const nm[] = { "GPU", "tải lên", "đọc về", "đọc về giữ Map" }; bool done[LEN(who)] = { false };
    fprintf(f, "  khối đồ hoạ lớn nhất:"); pthread_mutex_lock(&mem_mu);
    for (int row = 0; row < 24; row++) {
        int b = -1; for (int i = 0; i < (int)LEN(who); i++) if (!done[i] && who[i].n > 0 && (b < 0 || who[i].size * (u64)who[i].n > who[b].size * (u64)who[b].n)) b = i;
        if (b < 0) break;
        done[b] = true; fprintf(f, " %s%s %.2f x %d = %.0f;", nm[who[b].kind & 3], who[b].ram == RAM_TEXTURE ? " (ảnh)" : "", (double)who[b].size / 1048576.0, who[b].n, (double)who[b].size * who[b].n / 1048576.0);
    }
    pthread_mutex_unlock(&mem_mu); fprintf(f, " (MB)\n");
}
static bool gpu_dem;
static bool rate2x2(Dev *d) {
    PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR rates =
        (PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR)gipa(d->inst, "vkGetPhysicalDeviceFragmentShadingRatesKHR");
    u32 n = 0;
    VkPhysicalDeviceFragmentShadingRateKHR list[16] = {0};
    if (!rates || rates(d->phys, &n, NULL) != VK_SUCCESS || !n || n > LEN(list)) return false;
    for (u32 i = 0; i < n; i++) list[i].sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_KHR;
    return rates(d->phys, &n, list) == VK_SUCCESS && n <= LEN(list) && vrs_has_2x2(list, n);
}
static void dev_open(void) {
    const char *dem = getenv("VIGIL_DEM");
    gpu_dem = dem && !strcmp(dem, "1");
    Dev *d = &the_dev; u64 fp = fp_enter(); u32 n = 0; const char *why = NULL;
    pthread_mutex_init(&d->queue_mu, NULL);
    if (!lib_open()) why = "máy này không có Vulkan"; else if (!instance_open(d)) why = "driver Vulkan không mở được"; else if (!gpu_pick(d)) why = "không thấy GPU nào dùng được";
    if (why) goto out;
    d->vkEnumerateDeviceExtensionProperties(d->phys, NULL, &n, NULL);
    VkExtensionProperties *e = calloc(n + 1, sizeof(*e));
    if (!e) goto out;
    d->vkEnumerateDeviceExtensionProperties(d->phys, NULL, &n, e);
    features_ask(d, e, n);
    const char *st = getenv("VIGIL_STATS"); static VkPhysicalDeviceDeviceMemoryReportFeaturesEXT mf = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEVICE_MEMORY_REPORT_FEATURES_EXT, .deviceMemoryReport = VK_TRUE }; static VkDeviceDeviceMemoryReportCreateInfoEXT mr = { .sType = VK_STRUCTURE_TYPE_DEVICE_DEVICE_MEMORY_REPORT_CREATE_INFO_EXT, .pNext = &mf, .pfnUserCallback = drv_note };
    if (st && *st == '1' && ext_in(e, n, "VK_EXT_device_memory_report") && enabled_n < LEN(enabled)) {
        VkPhysicalDeviceFeatures2 query = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &mf };
        d->vkGetPhysicalDeviceFeatures2(d->phys, &query);
        if (mf.deviceMemoryReport) { enabled[enabled_n++] = "VK_EXT_device_memory_report"; drv_on = true; }
    }
    if (!have_surface) for (u32 i = 0; i < enabled_n; i++) if (!strcmp(enabled[i], "VK_KHR_swapchain")) enabled[i] = enabled[--enabled_n];
    const u32 original_n = enabled_n;
    void *original_features = fe.f2.pNext;
    const char *vrs_ext = VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME;
    VkPhysicalDeviceFragmentShadingRateFeaturesKHR rate = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR };
    if (opt_on(OPT_GPU_VRS) && d->api >= VK_API_VERSION_1_2 && enabled_n < LEN(enabled) &&
        ext_in(e, n, vrs_ext) && !dev_ext(d, vrs_ext)) {
        VkPhysicalDeviceFeatures2 query = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &rate };
        d->vkGetPhysicalDeviceFeatures2(d->phys, &query);
        if (rate.pipelineFragmentShadingRate && rate2x2(d)) {
            rate.primitiveFragmentShadingRate = rate.attachmentFragmentShadingRate = VK_FALSE;
            rate.pNext = fe.f2.pNext;
            fe.f2.pNext = &rate;
            enable(vrs_ext);
        }
    }
#ifdef VK_EXT_device_fault
    VkPhysicalDeviceFaultFeaturesEXT fault = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT };
    if (opt_on(OPT_GPU_VET) && ext_in(e, n, "VK_EXT_device_fault") && enabled_n < LEN(enabled)) {
        VkPhysicalDeviceFeatures2 query = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &fault };
        d->vkGetPhysicalDeviceFeatures2(d->phys, &query);
        if (fault.deviceFault) {
            enable("VK_EXT_device_fault");
            fault.deviceFaultVendorBinary = VK_FALSE;
            fault.pNext = fe.f2.pNext;
            fe.f2.pNext = &fault;
        }
    }
#endif
    if ((opt_on(OPT_SYNC_MAN) || image_level[IMAGE_FLUID] == 2) && dev_ext(d, "VK_KHR_swapchain") && ext_in(e, n, "VK_GOOGLE_display_timing"))
        enable("VK_GOOGLE_display_timing");
    free(e);
    if (!d->f13.dynamicRendering || !d->f13.synchronization2 || !d->f12.timelineSemaphore || !d->f12.hostQueryReset) { why = "driver Vulkan quá cũ (cần 1.3, hoặc 1.2 kèm dynamic rendering và synchronization2)"; goto out; }
    const float one[4] = { 1, .5f, .5f, .5f }; VkDeviceQueueCreateInfo q[16]; const u32 qn = queues_plan(d, q, one);
    VkDeviceCreateInfo i = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &fe.f2, .queueCreateInfoCount = qn, .pQueueCreateInfos = q, .enabledExtensionCount = enabled_n, .ppEnabledExtensionNames = enabled };
    if (drv_on) { mf.pNext = (void *)i.pNext; i.pNext = &mr; }
    bool device_scope = library_begin();
    VkResult r = d->vkCreateDevice(d->phys, &i, NULL, &d->h);
    fe.f2.pNext = original_features;
    if (r && enabled_n != original_n && (r == VK_ERROR_EXTENSION_NOT_PRESENT || r == VK_ERROR_FEATURE_NOT_PRESENT)) {
        i.enabledExtensionCount = enabled_n = original_n;
        r = d->vkCreateDevice(d->phys, &i, NULL, &d->h);
    }
    library_end(device_scope);
    if (r) { why = "driver Vulkan từ chối tạo thiết bị"; log_api("vkCreateDevice: %d", r); goto out; }
    if (opt_on(OPT_GPU_VRS)) fprintf(stderr, "vigil: Vulkan VRS %s\n",
                                    dev_ext(d, vrs_ext) ? "2x2 available" : "unsupported, using 1x1");
#define X(n) if (!(d->n = (PFN_##n)dev_proc(d, #n))) { why = "driver Vulkan thiếu hàm " #n; goto out; }
    DVK_DEVICE(X)
#undef X
#define X(n) d->n = (PFN_##n)d->vkGetDeviceProcAddr(d->h, #n);
    DVK_OPTIONAL(X)
#undef X
    if (dev_ext(d, "VK_GOOGLE_display_timing")) {
        man_past = (PFN_vkGetPastPresentationTimingGOOGLE)d->vkGetDeviceProcAddr(d->h, "vkGetPastPresentationTimingGOOGLE");
        man_cycle = (PFN_vkGetRefreshCycleDurationGOOGLE)d->vkGetDeviceProcAddr(d->h, "vkGetRefreshCycleDurationGOOGLE");
    }
    d->f11.pNext = d->f12.pNext = d->f13.pNext = NULL;
    d->vkGetDeviceQueue(d->h, d->family, 0, &d->queue);
    for (int k = 1; k < 3; k++) if (side_q[k].on) { d->vkGetDeviceQueue(d->h, side_q[k].family, side_q[k].index, &side_q[k].q); pthread_mutex_init(&side_q[k].own, NULL); side_q[k].mu = side_q[k].q == d->queue ? &d->queue_mu : &side_q[k].own; side_q[k].on = side_q[k].q != VK_NULL_HANDLE; }
    if (ext_on[X_MAINT5] && opt_on(OPT_GPU_AREA))
        d->area_grid = (__typeof__(d->area_grid))d->vkGetDeviceProcAddr(d->h, "vkGetRenderingAreaGranularityKHR");
    { const char *e = getenv("VIGIL_AREA_GRID"); d->area_test = e ? (u32)atoi(e) : 0; } // chỉ cho bài thử: driver phần mềm có lưới to bằng cả ảnh thử
    if (opt_on(OPT_GPU_AREA) && !d->area_grid && getenv("VIGIL_STATS"))
        fprintf(stderr, "gpu.vung: thiếu vkGetRenderingAreaGranularityKHR\n");
    have_priority = ext_on[X_PRIO]; if (ext_on[X_PAGE]) set_priority = (PFN_vkSetDeviceMemoryPriorityEXT)d->vkGetDeviceProcAddr(d->h, "vkSetDeviceMemoryPriorityEXT");
    if (ext_on[X_PLACED]) {
        PlacedProps pp = { .sType = (VkStructureType)ST_PLACED_PROPS }; VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &pp }; d->vkGetPhysicalDeviceProperties2(d->phys, &p2);
        const char *e = getenv("VIGIL_VK_PLACED"); if (e && *e == '1') low_wanted = true;
        map_align = pp.align; if (map_align && map_align <= 65536) map_at = (PFN_vkMapMemory2KHR)d->vkGetDeviceProcAddr(d->h, "vkMapMemory2KHR");
    }
    if (wow_on && dev_ext(d, "VK_EXT_external_memory_host")) {
        VkPhysicalDeviceExternalMemoryHostPropertiesEXT hp = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT }; VkPhysicalDeviceProperties2 p2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &hp }; d->vkGetPhysicalDeviceProperties2(d->phys, &p2);
        host_align = hp.minImportedHostPointerAlignment; if (host_align && host_align <= 65536) host_types = (PFN_vkGetMemoryHostPointerPropertiesEXT)d->vkGetDeviceProcAddr(d->h, "vkGetMemoryHostPointerPropertiesEXT");
    }
    if (opt_on(OPT_MEM_DYNAMIC)) atomic_store(&ram_zones[Z_VK].shrink, vk_shrink);
    ram_trimmer("khối GPU trống", 10, mem_trimmer, d);
    if (atomic_load(&ram_stats) || opt_on(OPT_GPU_SMOOTH)) {
        pthread_mutex_lock(&loads.mu);
        loads.dev = d;
        memset(loads.rate,0,sizeof loads.rate);
        if (atomic_load(&ram_stats)) {
            double rd, wr;
            load_disk(&rd,&wr);
        }
        pthread_mutex_unlock(&loads.mu);
    }
    if (atomic_load(&ram_stats) || fl_on()) {
        atomic_store(&ram_driver, drv_on);
        make_pool = d->vkCreateCommandPool; d->vkCreateCommandPool = count_pool;
        drop_pool = d->vkDestroyCommandPool; d->vkDestroyCommandPool = uncount_pool;
        make_graphics = d->vkCreateGraphicsPipelines; d->vkCreateGraphicsPipelines = count_graphics;
        make_compute = d->vkCreateComputePipelines; d->vkCreateComputePipelines = count_compute;
        drop_pipeline = d->vkDestroyPipeline; d->vkDestroyPipeline = uncount_pipeline;
    }
    if (opt_on(OPT_GPU_VET) || fl_on()) vet_install(d);
    bc_install(d); clip_install(d);
    formats_patch(d);
    cache_open(d);
    frame_gpu_name(d->name);
    atomic_store_explicit(&compile_gpu, d->name, memory_order_release);
    ready = d;
    log_api("GPU: %s, Vulkan %u.%u, %d MB", d->name, VK_API_VERSION_MAJOR(d->api), VK_API_VERSION_MINOR(d->api), d->gpu_memory_mb);
out:
    if (why) fprintf(stderr, "vigil: %s\n", why);
    fp_leave(fp);
}
Dev *dev_get(void) { pthread_once(&dev_once, dev_open); return ready; }

// Bộ nhớ đệm pipeline cất trên đĩa của ổ C:, để lần chơi sau khỏi dịch lại shader. Đầu tệp có cỡ và mã kiểm: tệp dở dang mà đưa cho driver thì có driver sập.
typedef struct { char magic[8]; u64 size, hash; u8 uuid[VK_UUID_SIZE]; u32 vendor, device, driver, zero; } CacheHead;
static char cache_path[1200]; static size_t cache_saved; static _Atomic u64 cache_next; static _Atomic bool cache_busy;
static u64 hash_more(u64 h, const u8 *p, size_t n) { for (; n >= 8; p += 8, n -= 8) { u64 v; memcpy(&v, p, 8); h = (h ^ v) * 1099511628211ull; h ^= h >> 29; } for (; n; p++, n--) h = (h ^ *p) * 1099511628211ull; return h; }
static u64 hash_of(const u8 *p, size_t n) { return hash_more(14695981039346656037ull, p, n); }
static CacheHead cache_head(const Dev *d, const u8 *p, size_t n) {
    CacheHead h = { .magic = "VGLPIPE", .size = n, .hash = hash_of(p, n), .vendor = d->props.vendorID, .device = d->props.deviceID, .driver = d->props.driverVersion };
    memcpy(h.uuid, d->props.pipelineCacheUUID, VK_UUID_SIZE);
    return h;
}
static void cache_open(Dev *d) {
    VkPipelineCacheCreateInfo i = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO }; u8 *p = NULL; CacheHead h; struct stat st;
    if (*vg_root && !stat(vg_root, &st)) {
        char dir[1100]; snprintf(dir, sizeof(dir), "%s/ProgramData", vg_root); mkdir(dir, 0755);
        snprintf(cache_path, sizeof(cache_path), "%s/vigil-pipeline-%08x.bin", dir, d->props.deviceID ^ d->props.vendorID << 16);
        FILE *f = fopen(cache_path, "rb");
        if (f && fread(&h, sizeof(h), 1, f) == 1 && h.size > 0 && h.size < 512ull << 20 && (p = malloc(h.size)) && fread(p, 1, h.size, f) == h.size) {
            const CacheHead own = cache_head(d, p, h.size);
            if (!memcmp(&own, &h, sizeof(h))) { i.initialDataSize = h.size; i.pInitialData = p; }
        }
        if (f) fclose(f);
    }
    if (d->vkCreatePipelineCache(d->h, &i, NULL, &d->cache)) { i.initialDataSize = 0; i.pInitialData = NULL; if (d->vkCreatePipelineCache(d->h, &i, NULL, &d->cache)) d->cache = VK_NULL_HANDLE; }
    cache_saved = i.initialDataSize;
    free(p);
}
static void *cache_save(void *arg) {
    extern void role_background(void) __attribute__((weak)); if (role_background) role_background();
    Dev *d = arg; size_t n = 0; u8 *p; char tmp[1240];
    if (d->cache && *cache_path && !d->vkGetPipelineCacheData(d->h, d->cache, &n, NULL) && n > cache_saved && n > 64 && (p = malloc(n))) {
        if (!d->vkGetPipelineCacheData(d->h, d->cache, &n, p)) {
            const CacheHead h = cache_head(d, p, n);
            snprintf(tmp, sizeof(tmp), "%s.%d", cache_path, (int)getpid());
            FILE *f = fopen(tmp, "wb");
            if (f) { const bool ok = fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(p, 1, n, f) == n; if (!fclose(f) && ok && !rename(tmp, cache_path)) cache_saved = n; else unlink(tmp); }
        }
        free(p);
    }
    atomic_store(&cache_busy, false);
    return NULL;
}
// ==== kho SPIR-V đã dịch ====
// Một tệp nối đuôi cho mỗi bản engine: [đầu mục][Shader phẳng]. Khóa là băm hai lượt của mã gốc và salt. Mỗi mục có mã kiểm riêng, hỏng thì bỏ qua và dịch lại.
bool spv_cache_get(const void *blob, size_t n, u64 salt, Shader *out);
void spv_cache_put(const void *blob, size_t n, u64 salt, const Shader *in);
u64 spv_opts_key(const ShOpts *o);
typedef struct { u64 k0, k1; u32 bytes, magic; u64 sum; } SpvHead;
typedef struct { u64 k0, k1; u64 at; u32 bytes; u64 sum; } SpvRow;
static pthread_mutex_t spv_mu = PTHREAD_MUTEX_INITIALIZER; static SpvRow *spv; static u32 spv_n, spv_cap; static int spv_fd = -1; static u64 spv_end; static bool spv_tried;
enum { SPV_MAGIC = 0x56505356, SPV_MOST = 256 << 20 };
static u64 spv_build(void) { // bản engine nào dịch: đổi mã dịch là đổi tên tệp
#ifdef VIGIL_SHADER_BUILD
    const u64 v[] = { sizeof(Shader), sizeof(ShRes), VIGIL_SHADER_BUILD, SPV_MAGIC };
#else
    Dl_info i; struct stat st; u64 v[4] = { sizeof(Shader), sizeof(ShRes), 0, 0 };
    if (dladdr((void *)&spv_build, &i) && i.dli_fname && (!stat(i.dli_fname, &st) || !stat("/proc/self/exe", &st))) { v[2] = (u64)st.st_size; v[3] = (u64)st.st_mtim.tv_sec * 1000000000ull + (u64)st.st_mtim.tv_nsec; }
#endif
    return hash_of((const u8 *)v, sizeof v);
}
static void spv_add(SpvRow r) { // bảng băm mở, cỡ lũy thừa 2
    if (spv_n * 2 >= spv_cap) {
        u32 cap = spv_cap ? spv_cap * 2 : 1024; SpvRow *t = calloc(cap, sizeof *t); if (!t) return;
        for (u32 k = 0; k < spv_cap; k++) if (spv[k].bytes) { u32 j = (u32)spv[k].k0; while (t[j & (cap - 1)].bytes) j++; t[j & (cap - 1)] = spv[k]; }
        free(spv); spv = t; spv_cap = cap;
    }
    u32 j = (u32)r.k0; while (spv[j & (spv_cap - 1)].bytes) j++;
    spv[j & (spv_cap - 1)] = r; spv_n++;
}
static const SpvRow *spv_find(u64 a, u64 b) { if (spv_cap) for (u32 j = (u32)a; spv[j & (spv_cap - 1)].bytes; j++) if (spv[j & (spv_cap - 1)].k0 == a && spv[j & (spv_cap - 1)].k1 == b) return &spv[j & (spv_cap - 1)]; return NULL; }
static void spv_open(void) { // giữ spv_mu
    opt_unit(OPT_GPU_PCACHE, "byte SPIR-V");
    spv_tried = true; struct stat st; char dir[1100], path[1200];
    if (!opt_on(OPT_GPU_PCACHE) || !*vg_root || stat(vg_root, &st)) return;
    snprintf(dir, sizeof dir, "%s/ProgramData", vg_root); mkdir(dir, 0755); snprintf(path, sizeof path, "%s/vigil-spv-%016llx.bin", dir, (unsigned long long)spv_build());
    char old[1200]; snprintf(old, sizeof old, "%s/vigil-spv.ten", dir); FILE *f = fopen(old, "r"); char was[1200] = ""; if (f) { if (!fgets(was, sizeof was, f)) *was = 0; fclose(f); }
    if (strcmp(was, path)) { if (strstr(was, "/vigil-spv-") && !strncmp(was, dir, strlen(dir)) && !strstr(was + strlen(dir) + 1, "/")) unlink(was); if ((f = fopen(old, "w"))) { fputs(path, f); fclose(f); } } // kho của bản engine trước: bỏ
    spv_fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644); if (spv_fd < 0 || fstat(spv_fd, &st)) return;
    SpvHead h; for (spv_end = 0; pread(spv_fd, &h, sizeof h, (off_t)spv_end) == sizeof h && h.magic == SPV_MAGIC && h.bytes && spv_end + sizeof h + h.bytes <= (u64)st.st_size; spv_end += sizeof h + h.bytes) if (!spv_find(h.k0, h.k1)) spv_add((SpvRow){ h.k0, h.k1, spv_end + sizeof h, h.bytes, h.sum });
}
u64 spv_opts_key(const ShOpts *o) {
    if (o->xfb && o->so_count) return 0;
    u32 v[16] = { o->push_size, o->demote, o->sample_shading, o->point_size, o->float_controls, o->xfb, opt_on(OPT_GPU_SPV), (o->vs_uav_compute ? 8u | (1u << 10) : 6u) }; memcpy(v + 8, o->spec, sizeof o->spec); u64 h = hash_of((const u8 *)v, sizeof v); return h ? h : 1;
}
static void spv_key(const void *blob, size_t n, u64 salt, u64 k[2]) { k[0] = hash_of(blob, n) ^ salt * 0x9E3779B97F4A7C15ull; u64 h = salt ^ 0xD6E8FEB86659FD93ull ^ n; const u8 *p = blob; for (; n >= 8; p += 8, n -= 8) { u64 w; memcpy(&w, p, 8); h = (h ^ w) * 0xff51afd7ed558ccdull; h ^= h >> 33; } for (; n; n--) h = (h ^ *p++) * 0xc4ceb9fe1a85ec53ull; k[1] = h; }
bool spv_cache_get(const void *blob, size_t n, u64 salt, Shader *out) {
    if (!opt_on(OPT_GPU_PCACHE) || !salt || !blob || !n) return false;
    u64 k[2]; spv_key(blob, n, salt, k);
    pthread_mutex_lock(&spv_mu);
    if (!spv_tried) spv_open();
    const SpvRow *r = spv_fd >= 0 ? spv_find(k[0], k[1]) : NULL;
    SpvRow row = r ? *r : (SpvRow){0};
    pthread_mutex_unlock(&spv_mu);
    if (row.bytes <= sizeof(Shader) || row.bytes > SPV_MOST) goto miss;
    // Read code directly into its final allocation. Keep private, untrusted
    // on-disk pointers out of the caller until sizes and checksum pass.
    _Static_assert(sizeof(Shader) % 8 == 0, "cache hash must split on a word boundary");
    Shader s;
    size_t bytes = row.bytes - sizeof s;
    u8 *p = malloc(bytes);
    if (!p) goto miss;
    struct iovec io[2] = { { &s, sizeof s }, { p, bytes } };
    if (preadv(spv_fd, io, 2, (off_t)row.at) != (ssize_t)row.bytes ||
        hash_more(hash_of((const u8 *)&s, sizeof s), p, bytes) != row.sum ||
        !s.words || s.words > bytes / 4 || s.words > 16u << 20 || s.res_n < 0 ||
        (u64)s.res_n * sizeof(ShRes) != bytes - s.words * 4 ||
        s.stage < 0 || s.stage >= SH_STAGES || s.in_n < 0 || s.in_n > 32 ||
        s.out_n < 0 || s.out_n > 64 || s.patch_n < 0 || s.patch_n > 32) {
        free(p);
        goto miss;
    }
    s.code = (u32 *)p;
    s.res = NULL;
    if (s.res_n) {
        size_t tail = (size_t)s.res_n * sizeof(ShRes);
        s.res = malloc(tail);
        if (!s.res) { free(p); goto miss; }
        memcpy(s.res, p + s.words * 4, tail);
        // Avoid retaining a large duplicated descriptor tail on long-lived shaders.
        if (tail > 4096) {
            u32 *shorter = realloc(p, s.words * 4);
            if (shorter) s.code = shorter;
        }
    }
    *out = s;
    compile_add(VC_HITS, 1);
    opt_count(OPT_GPU_PCACHE, s.words * 4);
    return true;
miss:
    compile_add(VC_MISSES, 1);
    return false;
}
void spv_cache_put(const void *blob, size_t n, u64 salt, const Shader *in) {
    if (!opt_on(OPT_GPU_PCACHE) || !salt || !blob || !n || !in->code || !in->words || in->words > 16u << 20 || in->res_n < 0) return;
    const size_t bytes = sizeof *in + in->words * 4 + (size_t)in->res_n * sizeof(ShRes); u8 *p = malloc(sizeof(SpvHead) + bytes); if (!p) return;
    u64 k[2]; spv_key(blob, n, salt, k); Shader s = *in; s.code = NULL; s.res = NULL; u8 *q = p + sizeof(SpvHead); memcpy(q, &s, sizeof s); memcpy(q + sizeof s, in->code, in->words * 4); if (in->res_n) memcpy(q + sizeof s + in->words * 4, in->res, (size_t)in->res_n * sizeof(ShRes));
    SpvHead h = { k[0], k[1], (u32)bytes, SPV_MAGIC, hash_of(q, bytes) }; memcpy(p, &h, sizeof h);
    pthread_mutex_lock(&spv_mu); if (!spv_tried) spv_open();
    if (spv_fd >= 0 && spv_end + sizeof h + bytes <= SPV_MOST && !spv_find(k[0], k[1])) {
        const ssize_t w = pwrite(spv_fd, p, sizeof h + bytes, (off_t)spv_end); // hai tiến trình cùng ghi thì mục sau đè mục trước: mã kiểm lo phần hỏng
        if (w == (ssize_t)(sizeof h + bytes)) { spv_add((SpvRow){ k[0], k[1], spv_end + sizeof h, (u32)bytes, h.sum }); spv_end += sizeof h + bytes; } else if (ftruncate(spv_fd, (off_t)spv_end)) spv_fd = -1;
    }
    pthread_mutex_unlock(&spv_mu); free(p);
}
static void cache_tick(Dev *d, bool now) { // ghi đĩa ở luồng riêng, 10 giây một lần, và khi swapchain đóng
    const u64 t = now_ns();
    if ((!now && t < atomic_load(&cache_next)) || atomic_exchange(&cache_busy, true)) return;
    const bool first = !atomic_exchange(&cache_next, t + 10000000000ull); pthread_t h;
    if (now) cache_save(d); else if (first || role_create(&h, NULL, cache_save, d)) atomic_store(&cache_busy, false); else pthread_detach(h);
}

// ==== bộ nhớ GPU ====
// Khối lớn cắt thành mảnh. Mỗi mảnh biết hai mảnh kề nó theo địa chỉ, mảnh trống nằm thêm trong giỏ theo cỡ (log2) của pool.
// Bật mem.motban: cỡ khối lớn dần theo nhu cầu (khối mới không quá một phần tư số đang dùng), khối trống lâu trả về máy, chọn mảnh vừa khít nhất thay vì mảnh đầu tiên gặp.
typedef struct Block Block;
typedef struct Chunk { VramEntry entry; struct Chunk *prev, *next, *bprev, *bnext; Block *block; u64 off, size; u32 want; u8 free, ram, kind, label, group; } Chunk; // want: phần thật sự xin, tính theo byte còn thiếu so với size
typedef struct { Chunk *bin[40]; int empties; u64 total; Block *blocks; } Pool;
struct Block { Pool *pool; Block *next; VkDeviceMemory mem; void *map; u64 size, used, idle; u32 type; float prio; void *host; }; // idle: ns lúc khối trống hẳn
static VramEntry *vram_live;
static _Atomic bool vram_high;
static Pool pools[VK_MAX_MEMORY_TYPES][3];                  // 0: ảnh, 1: buffer (và ảnh khi chung khối được), 2: vùng tạm của CPU, để riêng vì sống ngắn, nằm lẫn sẽ khoét lỗ giữa đồ sống lâu
static struct { u64 used, held, held_peak, pad, blocks, blocks_peak, allocs, frees; } ms; // canh bằng mem_mu. pad: phí vì canh lề và làm tròn
u64 dvk_memory_used(void) { pthread_mutex_lock(&mem_mu); u64 n = ms.used; pthread_mutex_unlock(&mem_mu); return n; }
void dvk_memory_stats(u64 out[8]) { pthread_mutex_lock(&mem_mu); memcpy(out, &ms, sizeof ms); pthread_mutex_unlock(&mem_mu); } // đang dùng, đang giữ của driver, đỉnh, phí canh lề, số khối, đỉnh số khối, số lần xin, số lần trả khối
bool dvk_memory_budget(Dev *d, u64 *budget, u64 *usage) { // số thật của máy cho phần nhớ GPU: được phép dùng bao nhiêu, tiến trình đang dùng bao nhiêu
    VkPhysicalDeviceMemoryBudgetPropertiesEXT b = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT }; VkPhysicalDeviceMemoryProperties2 m = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = d->mem_budget ? &b : NULL }; u32 h = 0; u64 most = 0;
    for (u32 i = 0; i < d->mem.memoryHeapCount; i++) if (d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT && d->mem.memoryHeaps[i].size > most) { most = d->mem.memoryHeaps[i].size; h = i; }
    *budget = most / 10 * 8; *usage = dvk_memory_used(); if (!d->mem_budget) return false;
    d->vkGetPhysicalDeviceMemoryProperties2(d->phys, &m); if (!b.heapBudget[h]) return false;
    *budget = b.heapBudget[h]; if (b.heapUsage[h]) *usage = b.heapUsage[h];
    return true;
}

#include "d3d_pool.inc"
// low_wanted: mọi vùng ánh xạ (Direct3D 12). Direct3D 9 và 11 của chương trình 32 bit thì chỉ vùng CPU ghi mỗi khung, tới LOW_MOST để còn địa chỉ cho game:
// thiếu nó thì mỗi lần Map một buffer 1 MB phải chép xuống rồi so cả 1 MB. Driver không làm được, hay hết hạn mức, thì về lại lối chép.
enum { LOW_MOST = 384 << 20 };
static bool low_fits(u64 size) { return low_wanted || (wow_on && !placed_off() && atomic_load_explicit(&low_held, memory_order_relaxed) + size <= LOW_MOST); }
// Driver không đặt được chỗ ánh xạ thì nhờ nó dùng luôn bộ nhớ mình xin sẵn dưới 2 GB
static void *host_low(Dev *d, VkMemoryAllocateInfo i, u64 size, VkDeviceMemory *out) {
    if (!host_types || !low_fits(size) || !wow_mmap) return NULL;
    size = (size + host_align - 1) & ~(host_align - 1);
    void *at = wow_mmap(size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0), *got; if (at == MAP_FAILED || !at) return NULL;
    VkMemoryHostPointerPropertiesEXT p = { .sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT };
    VkImportMemoryHostPointerInfoEXT im = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .pNext = i.pNext, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = at };
    i.pNext = &im; i.allocationSize = size;
    if (host_types(d->h, im.handleType, at, &p) || !(p.memoryTypeBits >> i.memoryTypeIndex & 1) || d->vkAllocateMemory(d->h, &i, NULL, out)) { munmap(at, size); return NULL; }
    if (d->vkMapMemory(d->h, *out, 0, VK_WHOLE_SIZE, 0, &got) || got != at) { d->vkFreeMemory(d->h, *out, NULL); *out = VK_NULL_HANDLE; munmap(at, size); return NULL; }
    return at;
}
static void *map_low(Dev *d, VkDeviceMemory m, u64 size) { // chương trình 32 bit: đặt vùng ánh xạ dưới 2 GB để nó ghi thẳng, khỏi giữ thêm bản chép ở vùng thấp
    if (!map_at || !low_fits(size) || !wow_mmap || size & (map_align - 1)) return NULL;
    void *at = wow_mmap(size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0), *got = NULL; if (at == MAP_FAILED || !at) return NULL;
    PlacedInfo pl = { .sType = (VkStructureType)ST_PLACED_INFO, .at = at }; VkMemoryMapInfoKHR i = { .sType = VK_STRUCTURE_TYPE_MEMORY_MAP_INFO_KHR, .pNext = &pl, .flags = MAP_PLACED_BIT, .memory = m, .size = size };
    if (((uintptr_t)at & (map_align - 1)) || map_at(d->h, &i, &got) || !got) { munmap(at, size); return NULL; }
    return got;
}
static VkResult mem_raw(Dev *d, u32 type, u64 size, VkImage image, VkBuffer buffer, bool address, bool low, VkDeviceMemory *out, void **map, void **host) {
    VkMemoryDedicatedAllocateInfo own = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = image, .buffer = image ? VK_NULL_HANDLE : buffer };
    VkMemoryAllocateFlagsInfo fl = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .pNext = image || buffer ? &own : NULL, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
    VkMemoryPriorityAllocateInfoEXT pr = { .sType = VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT, .pNext = address ? (void *)&fl : fl.pNext, .priority = image ? 1.f : .5f }; // ảnh đích vẽ xin khối riêng: bị đẩy ra ngoài là đứng khung
    VkMemoryAllocateInfo i = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = have_priority ? &pr : pr.pNext, .allocationSize = size, .memoryTypeIndex = type };
    const bool seen = d->mem.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    if (low && seen && !image && !buffer && !map_at && (*map = *host = host_low(d, i, size, out))) return VK_SUCCESS;
    VkResult r = d->vkAllocateMemory(d->h, &i, NULL, out);
    *map = !r && low && d->mem.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT ? map_low(d, *out, size) : NULL;
    if (!r && !*map && d->mem.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT && (r = d->vkMapMemory(d->h, *out, 0, VK_WHOLE_SIZE, 0, map))) { d->vkFreeMemory(d->h, *out, NULL); *out = VK_NULL_HANDLE; }
    return r;
}
static bool block_low(const Block *b) { return wow_on && b->map && !((u64)b->map >> 31); }
static void block_free(Dev *d, Block *b) {
    d->vkFreeMemory(d->h, b->mem, NULL);
    if (block_low(b)) { atomic_fetch_sub_explicit(&low_held, b->size, memory_order_relaxed); if (!b->host && wow_unmapped) wow_unmapped(b->map, b->size); } // driver tự gỡ vùng nó đặt
    if (b->host) munmap(b->host, (b->size + host_align - 1) & ~(host_align - 1));
    free(b);
}
static Block *block_new(Dev *d, Pool *p, u32 type, u64 size, VkImage image, VkBuffer buffer, bool address, bool low, Chunk **whole) {
    if (opt_on(OPT_MEM_DYNAMIC)) {
        u64 cap = ram_max(Z_VK);
        if (size > cap || ms.held > cap - size) return NULL;
    }
    Block *b = calloc(1, sizeof(*b)); Chunk *k = calloc(1, sizeof(*k));
    if (!b || !k || mem_raw(d, type, size, image, buffer, address, low, &b->mem, &b->map, &b->host)) { free(b); free(k); return NULL; }
    if (block_low(b)) atomic_fetch_add_explicit(&low_held, size, memory_order_relaxed);
    b->pool = p; b->size = k->size = size; b->type = type; k->block = b; b->prio = image ? 1.f : .5f;
    if (p) { b->next = p->blocks; p->blocks = b; p->total += size; }
    if (p) ram_note(LOG_FREE, (i64)size);
    ms.held += size; ms.blocks++; if (ms.held > ms.held_peak) ms.held_peak = ms.held;
    if (ms.blocks > ms.blocks_peak) ms.blocks_peak = ms.blocks;
    ram_add(RAM_OTHER, (i64)size); // phần khối chưa ai dùng nằm ở mục "khác"
    *whole = k;
    return b;
}
static void block_unlink(Block *b) { // Khối trống đã rời giỏ, giữ mem_mu.
    Pool *p = b->pool; if (p) { for (Block **q = &p->blocks; *q; q = &(*q)->next) if (*q == b) { *q = b->next; break; } p->total -= b->size; }
    if (p) ram_note(LOG_FREE, -(i64)b->size);
    ms.held -= b->size; ms.blocks--; ms.frees++; ram_add(RAM_OTHER, -(i64)b->size);
}
static void block_drop(Dev *d, Block *b, Chunk *k) {
    block_unlink(b);
    block_free(d, b); free(k);
}
static u64 mem_trim(Dev *d, u64 older) { // trả các khối trống từ trước mốc `older` (ns)
    u64 got = 0; pthread_mutex_lock(&mem_mu);
    for (u32 t = 0; t < d->mem.memoryTypeCount; t++) for (int l = 0; l < 3; l++) {
        Pool *p = &pools[t][l]; if (!p->empties) continue;
        for (int b = 0; b < 40; b++) for (Chunk *k = p->bin[b]; k;) { Chunk *n = k->bnext; if (!k->prev && !k->next && k->block->idle <= older) { bin_out(p, k); p->empties--; got += k->size; block_drop(d, k->block, k); } k = n; }
    }
    if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_VK, ms.held, ms.used);
    pthread_mutex_unlock(&mem_mu); if (got) { opt_unit(OPT_MEM_SINGLE, "byte trả lại"); opt_count(OPT_MEM_SINGLE, got); }
    return got;
}
static void vk_shrink(int level) {
    static const u64 delay[] = { 4000000000ull, 2000000000ull, 500000000ull, 0 };
    u64 t = now_ns();
    if (t >= delay[level]) mem_trim(&the_dev, t - delay[level]);
}
#include "bo_nho_gpu.inc"
void gpu_group(const GpuMem *m, unsigned group) {
    if (!m->block || !opt_on(OPT_MEM_VRAM_LOG)) return;
    pthread_mutex_lock(&mem_mu);
    ((Chunk *)m->block)->group = group;
    pthread_mutex_unlock(&mem_mu);
}
static void buffer_report(void) {
    static _Atomic u64 next;
    u64 now = now_ns(), prev = atomic_load(&next);
    if (now < prev || !atomic_compare_exchange_strong(&next, &prev, now + 500000000ull)) return;
    static const char *const names[] = {"khac","raw_bc","dem_ao","heap_upload","heap_readback","noi_bo"};
    VramGroup groups[2][VR_GROUPS] = {0};
    pthread_mutex_lock(&mem_mu);
    for (VramEntry *e = vram_live; e; e = e->next)
        if (e->kind == VR_BUFFER || e->kind == VR_STAGE)
            vram_record(&groups[e->kind == VR_STAGE][((Chunk *)e)->group], e->bytes);
    pthread_mutex_unlock(&mem_mu);
    for (unsigned i = 0; i < 2; i++) {
        char line[1024];
        int pos = snprintf(line, sizeof line, "[vram %s MiB n top5]", i ? "staging" : "buffer");
        for (unsigned j = 0; j < VR_GROUPS; j++) {
            VramGroup *g = &groups[i][j];
            const double mb = 1048576.;
            pos += snprintf(line + pos, sizeof line - pos, " %s=%.3f/%u/%.3f,%.3f,%.3f,%.3f,%.3f",
                names[j], g->bytes/mb, g->count, g->top[0]/mb, g->top[1]/mb,
                g->top[2]/mb, g->top[3]/mb, g->top[4]/mb);
        }
        fprintf(stderr, "%s\n", line);
    }
    bc_file_report(stderr);
    opt_count(OPT_VRAM_SPLIT, 1);
}
void dvk_memory_tick(Dev *d) {
    if (opt_on(OPT_VRAM_RUSH)) vram_pretrim(d);
    if (opt_on(OPT_MEM_VK_BUDGET) || opt_on(OPT_MEM_BC_BACK) || opt_on(OPT_MEM_VRAM_LOG)) vram_tick(d);
    if (opt_on(OPT_MEM_VRAM_LOG) && opt_on(OPT_VRAM_SPLIT)) buffer_report();
    if (opt_on(OPT_MEM_DYNAMIC)) return;
    static _Atomic u64 next; u64 t = now_ns(), n = atomic_load(&next); if (t < n || !opt_on(OPT_MEM_SINGLE) || !atomic_compare_exchange_strong(&next, &n, t + 250000000ull)) return; mem_trim(d, t - 500000000ull); } // gọi mỗi khung: khối trống quá nửa giây thì trả máy
static u64 mem_trimmer(int level, void *who) { (void)level; return opt_on(OPT_MEM_TRIM) && !opt_on(OPT_MEM_DYNAMIC) ? mem_trim(who, now_ns()) : 0; }
static bool shared_mem(const Dev *d) { return d->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU || d->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU; } // CPU và GPU chung một bộ nhớ
static int type_score(const Dev *d, u32 t, int kind, u64 size, bool direct) { // âm: không dùng
    const VkMemoryPropertyFlags f = d->mem.memoryTypes[t].propertyFlags;
    const bool local = f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, seen = f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, cached = f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT, coherent = f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (f & (VK_MEMORY_PROPERTY_PROTECTED_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT | VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD | VK_MEMORY_PROPERTY_DEVICE_UNCACHED_BIT_AMD)) return -1;
    if (kind == MEM_GPU && direct) return local * 8 + seen * 4 + coherent * 2 + !cached;
    if (kind == MEM_GPU) return local * 8 + !seen * 2 + !cached;
    if (!seen) return -1;
    if (kind == MEM_LIVE) return coherent * 8 + cached * 4 + !local;
    if (kind == MEM_READBACK) return cached * 8 + coherent * 4 + !local;
    const u64 heap = d->mem.memoryHeaps[d->mem.memoryTypes[t].heapIndex].size; // card rời kiểu cũ chỉ mở 256 MB cho CPU: để dành cho dữ liệu nhỏ
    return (local && (heap > 512ull << 20 || size <= 1 << 20)) * 8 + coherent * 4 + !cached;
}
static u64 block_size(const Pool *p, u64 need, u64 cap) { // khối kế tiếp: cỡ một phần tư pool, từ 1 MB tới cap, và đủ cho lần xin này
    u64 n = 1ull << 20; while (n < cap && n < p->total / 4) n *= 2;
    if (n < need * 16) { const u64 one = (need + 4095) & ~4095ull; n = (n < one ? 1 : n / one + (n % one * 2 >= one)) * one; } // đồ to so với khối: khối chứa vừa tròn vài món, khỏi thừa đuôi
    return n;
}
static bool alloc_piece(bool target, Dev *d, const VkMemoryRequirements *q, int kind, bool linear, bool dedicated, VkImage image, VkBuffer buffer, GpuMem *out) {
    if (opt_on(OPT_MEM_EMPTY) && ram_guard(q->size)) {
        u64 freed = mem_trim(d, now_ns());
        opt_count(OPT_MEM_EMPTY, freed);
    }
    u8 order[VK_MAX_MEMORY_TYPES]; int score[VK_MAX_MEMORY_TYPES], n = 0; u64 fp = fp_enter();
    memset(out, 0, sizeof(*out)); const bool direct = kind == MEM_GPU && linear && buffer && opt_on(OPT_MEM_DIRECT) && shared_mem(d), one = opt_on(OPT_MEM_SINGLE) || opt_on(OPT_MEM_DYNAMIC); if (direct) opt_count(OPT_MEM_DIRECT, 0);
    for (u32 t = 0; t < d->mem.memoryTypeCount; t++) {
        const int s = q->memoryTypeBits >> t & 1 ? type_score(d, t, kind, q->size, direct) : -1;
        if (s < 0) continue;
        int k = n++;
        while (k && score[k - 1] < s) { score[k] = score[k - 1]; order[k] = order[k - 1]; k--; }
        score[k] = s; order[k] = (u8)t;
    }
    const bool address = d->f12.bufferDeviceAddress; const u8 ram = kind != MEM_GPU ? RAM_UPLOAD : linear ? RAM_BUFFER : RAM_TEXTURE;
    for (int i = 0; i < n; i++) {
        const u32 t = order[i]; const VkMemoryPropertyFlags f = d->mem.memoryTypes[t].propertyFlags; const u64 heap = d->mem.memoryHeaps[d->mem.memoryTypes[t].heapIndex].size;
        const bool coherent = f & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, seen = f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        u64 align = q->alignment ? q->alignment : 1, size = q->size ? q->size : 1, atom = d->props.limits.nonCoherentAtomSize, full = 64ull << 20, gran = d->props.limits.bufferImageGranularity;
        if (seen && !coherent) { if (align < atom) align = atom; size = (size + atom - 1) & ~(atom - 1); } // flush một mảnh không được đụng mảnh bên cạnh
        while (full > heap / 8 && full > 4ull << 20) full /= 2;
        const bool mix = one && gran > 1 && gran <= 1024; // ảnh và buffer ở chung khối, mỗi mảnh tròn trang của GPU: phí vài trăm byte mà bớt được cả một khối dở
        if (mix) { if (align < gran) align = gran; size = (size + gran - 1) & ~(gran - 1); }
        Pool *p = &pools[t][one && kind != MEM_GPU ? 2 : mix || linear || gran <= 1]; Chunk *k = NULL;
        const bool alone = dedicated || size > full / 2;
        pthread_mutex_lock(&mem_mu);
        if (target) {
            k = pool_find(p, size, align, true);
            if (k) opt_count(OPT_MEM_RT_POOL, size);
        } else if (!alone) k = pool_find(p, size, align, one);
        if (!k && opt_on(OPT_MEM_VK_REUSE)) {
            k = pool_rescue(p, size, align, dedicated, alone, one);
            if (k) opt_count(OPT_MEM_VK_REUSE, size);
        }
        if (k && !k->block->used) p->empties--;
        if (!k && alone && target && size <= full / 2 && !(opt_on(OPT_MEM_VK_BUDGET) && atomic_load(&vram_high))) {
            // Vừa đủ cho đích đầu, vẫn cho phép cắt lại khi hết đời.
            block_new(d, p, t, size, VK_NULL_HANDLE, VK_NULL_HANDLE, address, false, &k);
        }
        // VkMemoryDedicatedAllocateInfo đòi đúng cỡ ảnh. Chỉ mảnh dùng chung mới cần đệm.
        if (!k && alone) block_new(d, NULL, t, dedicated && image ? q->size : size, dedicated ? image : VK_NULL_HANDLE, dedicated ? buffer : VK_NULL_HANDLE, address, kind != MEM_GPU || (direct && low_wanted), &k);
        if (one && !alone) full = block_size(p, size, kind != MEM_GPU && full > 8ull << 20 ? 8ull << 20 : full); // vùng tạm: khối nhỏ thì dễ trống hẳn để trả
        if (opt_on(OPT_MEM_DYNAMIC) && !alone) {
            u64 limit = ram_max(Z_VK) / (kind == MEM_GPU ? 64 : 256);
            if (full > limit) full = size > limit ? size : limit;
            u64 room = ram_max(Z_VK);
            if (ms.held >= room || full > room - ms.held) full = size;
        }
        if (opt_on(OPT_MEM_VK_BUDGET) && atomic_load(&vram_high) && !alone && full > (2ull << 20))
            full = size > (2ull << 20) ? size : 2ull << 20;
        for (; !k && !alone && full >= size; full /= 2) {
            Chunk *w;
            if (!block_new(d, p, t, full, VK_NULL_HANDLE, VK_NULL_HANDLE, address, kind != MEM_GPU, &w)) continue;
            bin_in(p, w);
            k = pool_find(p, size, align, false);
            if (!k) p->empties++;
            break;
        }
        if (k) {
            if (opt_on(OPT_MEM_VRAM_LOG))
                vram_add(&vram_live, &k->entry, k->size, kind != MEM_GPU ? VR_STAGE : linear ? VR_BUFFER : VR_TEXTURE);
            if (opt_on(OPT_VRAM_SPLIT))
                k->group = !linear ? VR_OTHER : !buffer && kind == MEM_GPU ? VR_DEFAULT : VR_INTERNAL;
            k->label = ram == RAM_UPLOAD ? LOG_UP : linear ? LOG_BUF : LOG_IMG;
            ram_note(k->label, (i64)k->size);
            if (atomic_load(&ram_stats)) bin_note(k->label, kind, k->size, 1);
            if (k->block->pool) ram_note(LOG_FREE, -(i64)k->size);
            k->ram = ram; k->kind = (u8)kind; who_note(ram, (u8)kind, k->size, 1); k->want = (u32)(k->size - (q->size < k->size ? q->size : k->size)); k->block->used += k->size;
            ms.used += k->size; ms.pad += k->want; ms.allocs++; ram_add(ram, (i64)k->size); ram_add(RAM_OTHER, -(i64)k->size);
        }
        if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_VK, ms.held, ms.used);
        pthread_mutex_unlock(&mem_mu);
        if (!k) continue;
        out->mem = k->block->mem; out->off = k->off; out->size = k->size; out->block = k; out->type = t; out->coherent = coherent || !seen;
        out->map = k->block->map ? (u8 *)k->block->map + k->off : NULL;
        fp_leave(fp);
        return true;
    }
    fp_leave(fp);
    return false;
}
bool gpu_alloc(Dev *d, const VkMemoryRequirements *q, int kind, bool linear, bool dedicated, VkImage image, VkBuffer buffer, GpuMem *out) {
    return alloc_piece(false, d, q, kind, linear, dedicated, image, buffer, out);
}
bool gpu_target(Dev *d, const VkMemoryRequirements *q, bool dedicated, VkImage image, GpuMem *out) {
    return alloc_piece(true, d, q, MEM_GPU, false, dedicated, image, VK_NULL_HANDLE, out);
}
void gpu_heap_kind(const GpuMem *m, u32 flags) {
    Chunk *k = m->block;
    if (!k) return;
    pthread_mutex_lock(&mem_mu);
    k->entry.kind = vram_heap_kind(flags);
    pthread_mutex_unlock(&mem_mu);
}
void gpu_bound(const GpuMem *m, u64 at) {
    Chunk *k = m->block;
    if (k) atomic_store_explicit(&k->entry.bound, at, memory_order_relaxed);
}
void gpu_touch(const GpuMem *m) {
    Chunk *k = m ? m->block : NULL;
    if (k) atomic_store_explicit(&k->entry.at, now_ns(), memory_order_relaxed);
}
void gpu_label(const GpuMem *m, int label) {
    if (label == LOG_RT && m->block && opt_on(OPT_MEM_VRAM_LOG)) {
        pthread_mutex_lock(&mem_mu);
        ((Chunk *)m->block)->entry.kind = VR_TARGET;
        pthread_mutex_unlock(&mem_mu);
    }
    Chunk *k = m->block;
    if (k && atomic_load_explicit(&ram_stats, memory_order_relaxed)) {
        pthread_mutex_lock(&mem_mu);
        if (k->label != label) {
            ram_log_add(k->label, -(i64)k->size);
            bin_note(k->label, k->kind, k->size, -1);
            k->label = (u8)label;
            bin_note(k->label, k->kind, k->size, 1);
            ram_log_add(label, (i64)k->size);
        }
        pthread_mutex_unlock(&mem_mu);
    }
}
void gpu_free(Dev *d, GpuMem *m) {
    Chunk *k = m->block;
    if (!k) return;
    Block *b = k->block; Pool *p = b->pool; bool drop = !p;
    bool release = opt_on(OPT_MEM_EMPTY) && ram_guard(0);
    pthread_mutex_lock(&mem_mu);
    vram_remove(&k->entry);
    ram_note(k->label, -(i64)k->size);
    if (atomic_load(&ram_stats)) bin_note(k->label, k->kind, k->size, -1);
    if (p) ram_note(LOG_FREE, (i64)k->size);
    who_note(k->ram, k->kind, k->size, -1); ms.used -= k->size; ms.pad -= k->want; k->want = 0; b->used -= k->size; ram_add(k->ram, -(i64)k->size); ram_add(RAM_OTHER, (i64)k->size);
    if (p) {
        Chunk *o = k->prev;
        if (o && o->free) { bin_out(p, o); o->size += k->size; o->next = k->next; if (k->next) k->next->prev = o; free(k); k = o; }
        o = k->next;
        if (o && o->free) { bin_out(p, o); k->size += o->size; k->next = o->next; if (o->next) o->next->prev = k; free(o); }
        const bool empty = !k->prev && !k->next;
        if (pool_release(empty, release, p->empties, b->size)) drop = true; // giữ lại một khối trống để khỏi xin đi xin lại
        else { bin_in(p, k); if (empty) { p->empties++; b->idle = now_ns(); } }
    }
    if (drop) block_drop(d, b, k);
    if (opt_on(OPT_MEM_DYNAMIC)) ram_sample(Z_VK, ms.held, ms.used);
    pthread_mutex_unlock(&mem_mu);
    memset(m, 0, sizeof(*m));
}
void gpu_priority(GpuMem *m, float p) { // D3D12 SetResidencyPriority, Evict: chỉ đổi được khi tài nguyên có khối riêng
    Chunk *k = m->block; if (!k || k->block->pool || !set_priority) return;
    pthread_mutex_lock(&mem_mu); if (k->block->prio != p) { k->block->prio = p; set_priority(the_dev.h, k->block->mem, p); } pthread_mutex_unlock(&mem_mu);
}

// ==== định dạng ====
#define VF(n) VK_FORMAT_##n
#define A_(...) __VA_ARGS__
enum { I_ = VK_COMPONENT_SWIZZLE_IDENTITY, Z_ = VK_COMPONENT_SWIZZLE_ZERO, O_ = VK_COMPONENT_SWIZZLE_ONE, R_ = VK_COMPONENT_SWIZZLE_R, G_ = VK_COMPONENT_SWIZZLE_G, B_ = VK_COMPONENT_SWIZZLE_B, AA_ = VK_COMPONENT_SWIZZLE_A };
#define ROW(i, nm, v, s, dp, ui, by, tl, c, k) [i] = { VF(v), VF(s), VF(dp), VF(ui), by, 1, 1, tl, c, k, { 0 }, nm }
#define SWZ(i, nm, v, s, dp, ui, by, tl, c, k, a, b, x, y) [i] = { VF(v), VF(s), VF(dp), VF(ui), by, 1, 1, tl, c, k, { a, b, x, y }, nm }
#define BLK(i, nm, v, s, ui, by, tl, c) [i] = { VF(v), VF(s), 0, VF(ui), by, 4, 4, tl, c, 0, { 0 }, nm }
#define UNDEF UNDEFINED
static DxFmt formats[192] = {
    ROW(1, "R32G32B32A32_TYPELESS", R32G32B32A32_SFLOAT, UNDEF, UNDEF, R32G32B32A32_UINT, 16, 1, 4, 0), ROW(2, "R32G32B32A32_FLOAT", R32G32B32A32_SFLOAT, UNDEF, UNDEF, R32G32B32A32_UINT, 16, 1, 4, 0),
    ROW(3, "R32G32B32A32_UINT", R32G32B32A32_UINT, UNDEF, UNDEF, R32G32B32A32_UINT, 16, 1, 4, 2), ROW(4, "R32G32B32A32_SINT", R32G32B32A32_SINT, UNDEF, UNDEF, R32G32B32A32_UINT, 16, 1, 4, 1),
    ROW(5, "R32G32B32_TYPELESS", R32G32B32_SFLOAT, UNDEF, UNDEF, R32G32B32_UINT, 12, 5, 3, 0), ROW(6, "R32G32B32_FLOAT", R32G32B32_SFLOAT, UNDEF, UNDEF, R32G32B32_UINT, 12, 5, 3, 0),
    ROW(7, "R32G32B32_UINT", R32G32B32_UINT, UNDEF, UNDEF, R32G32B32_UINT, 12, 5, 3, 2), ROW(8, "R32G32B32_SINT", R32G32B32_SINT, UNDEF, UNDEF, R32G32B32_UINT, 12, 5, 3, 1),
    ROW(9, "R16G16B16A16_TYPELESS", R16G16B16A16_SFLOAT, UNDEF, UNDEF, R32G32_UINT, 8, 9, 4, 0), ROW(10, "R16G16B16A16_FLOAT", R16G16B16A16_SFLOAT, UNDEF, UNDEF, R32G32_UINT, 8, 9, 4, 0),
    ROW(11, "R16G16B16A16_UNORM", R16G16B16A16_UNORM, UNDEF, UNDEF, R32G32_UINT, 8, 9, 4, 0), ROW(12, "R16G16B16A16_UINT", R16G16B16A16_UINT, UNDEF, UNDEF, R32G32_UINT, 8, 9, 4, 2),
    ROW(13, "R16G16B16A16_SNORM", R16G16B16A16_SNORM, UNDEF, UNDEF, R32G32_UINT, 8, 9, 4, 0), ROW(14, "R16G16B16A16_SINT", R16G16B16A16_SINT, UNDEF, UNDEF, R32G32_UINT, 8, 9, 4, 1),
    ROW(15, "R32G32_TYPELESS", R32G32_SFLOAT, UNDEF, UNDEF, R32G32_UINT, 8, 15, 2, 0), ROW(16, "R32G32_FLOAT", R32G32_SFLOAT, UNDEF, UNDEF, R32G32_UINT, 8, 15, 2, 0),
    ROW(17, "R32G32_UINT", R32G32_UINT, UNDEF, UNDEF, R32G32_UINT, 8, 15, 2, 2), ROW(18, "R32G32_SINT", R32G32_SINT, UNDEF, UNDEF, R32G32_UINT, 8, 15, 2, 1),
    ROW(19, "R32G8X24_TYPELESS", D32_SFLOAT_S8_UINT, UNDEF, D32_SFLOAT_S8_UINT, UNDEF, 8, 19, 2, 0), ROW(20, "D32_FLOAT_S8X24_UINT", D32_SFLOAT_S8_UINT, UNDEF, D32_SFLOAT_S8_UINT, UNDEF, 8, 19, 2, 0),
    ROW(21, "R32_FLOAT_X8X24_TYPELESS", D32_SFLOAT_S8_UINT, UNDEF, D32_SFLOAT_S8_UINT, UNDEF, 8, 19, 1, 0), SWZ(22, "X32_TYPELESS_G8X24_UINT", D32_SFLOAT_S8_UINT, UNDEF, D32_SFLOAT_S8_UINT, UNDEF, 8, 19, 1, 2, Z_, R_, Z_, O_),
    ROW(23, "R10G10B10A2_TYPELESS", A2B10G10R10_UNORM_PACK32, UNDEF, UNDEF, R32_UINT, 4, 23, 4, 0), ROW(24, "R10G10B10A2_UNORM", A2B10G10R10_UNORM_PACK32, UNDEF, UNDEF, R32_UINT, 4, 23, 4, 0),
    ROW(25, "R10G10B10A2_UINT", A2B10G10R10_UINT_PACK32, UNDEF, UNDEF, R32_UINT, 4, 23, 4, 2), ROW(26, "R11G11B10_FLOAT", B10G11R11_UFLOAT_PACK32, UNDEF, UNDEF, R32_UINT, 4, 0, 3, 0),
    ROW(27, "R8G8B8A8_TYPELESS", R8G8B8A8_UNORM, R8G8B8A8_SRGB, UNDEF, R32_UINT, 4, 27, 4, 0), ROW(28, "R8G8B8A8_UNORM", R8G8B8A8_UNORM, R8G8B8A8_SRGB, UNDEF, R32_UINT, 4, 27, 4, 0),
    ROW(29, "R8G8B8A8_UNORM_SRGB", R8G8B8A8_SRGB, R8G8B8A8_SRGB, UNDEF, R32_UINT, 4, 27, 4, 0), ROW(30, "R8G8B8A8_UINT", R8G8B8A8_UINT, UNDEF, UNDEF, R32_UINT, 4, 27, 4, 2),
    ROW(31, "R8G8B8A8_SNORM", R8G8B8A8_SNORM, UNDEF, UNDEF, R32_UINT, 4, 27, 4, 0), ROW(32, "R8G8B8A8_SINT", R8G8B8A8_SINT, UNDEF, UNDEF, R32_UINT, 4, 27, 4, 1),
    ROW(33, "R16G16_TYPELESS", R16G16_SFLOAT, UNDEF, UNDEF, R32_UINT, 4, 33, 2, 0), ROW(34, "R16G16_FLOAT", R16G16_SFLOAT, UNDEF, UNDEF, R32_UINT, 4, 33, 2, 0), ROW(35, "R16G16_UNORM", R16G16_UNORM, UNDEF, UNDEF, R32_UINT, 4, 33, 2, 0),
    ROW(36, "R16G16_UINT", R16G16_UINT, UNDEF, UNDEF, R32_UINT, 4, 33, 2, 2), ROW(37, "R16G16_SNORM", R16G16_SNORM, UNDEF, UNDEF, R32_UINT, 4, 33, 2, 0), ROW(38, "R16G16_SINT", R16G16_SINT, UNDEF, UNDEF, R32_UINT, 4, 33, 2, 1),
    ROW(39, "R32_TYPELESS", R32_SFLOAT, UNDEF, D32_SFLOAT, R32_UINT, 4, 39, 1, 0), ROW(40, "D32_FLOAT", D32_SFLOAT, UNDEF, D32_SFLOAT, UNDEF, 4, 39, 1, 0), ROW(41, "R32_FLOAT", R32_SFLOAT, UNDEF, D32_SFLOAT, R32_UINT, 4, 39, 1, 0),
    ROW(42, "R32_UINT", R32_UINT, UNDEF, UNDEF, R32_UINT, 4, 39, 1, 2), ROW(43, "R32_SINT", R32_SINT, UNDEF, UNDEF, R32_UINT, 4, 39, 1, 1),
    ROW(44, "R24G8_TYPELESS", D24_UNORM_S8_UINT, UNDEF, D24_UNORM_S8_UINT, UNDEF, 4, 44, 2, 0), ROW(45, "D24_UNORM_S8_UINT", D24_UNORM_S8_UINT, UNDEF, D24_UNORM_S8_UINT, UNDEF, 4, 44, 2, 0),
    ROW(46, "R24_UNORM_X8_TYPELESS", D24_UNORM_S8_UINT, UNDEF, D24_UNORM_S8_UINT, UNDEF, 4, 44, 1, 0), SWZ(47, "X24_TYPELESS_G8_UINT", D24_UNORM_S8_UINT, UNDEF, D24_UNORM_S8_UINT, UNDEF, 4, 44, 1, 2, Z_, R_, Z_, O_),
    ROW(48, "R8G8_TYPELESS", R8G8_UNORM, UNDEF, UNDEF, R16_UINT, 2, 48, 2, 0), ROW(49, "R8G8_UNORM", R8G8_UNORM, UNDEF, UNDEF, R16_UINT, 2, 48, 2, 0), ROW(50, "R8G8_UINT", R8G8_UINT, UNDEF, UNDEF, R16_UINT, 2, 48, 2, 2),
    ROW(51, "R8G8_SNORM", R8G8_SNORM, UNDEF, UNDEF, R16_UINT, 2, 48, 2, 0), ROW(52, "R8G8_SINT", R8G8_SINT, UNDEF, UNDEF, R16_UINT, 2, 48, 2, 1),
    ROW(53, "R16_TYPELESS", R16_UNORM, UNDEF, D16_UNORM, R16_UINT, 2, 53, 1, 0), ROW(54, "R16_FLOAT", R16_SFLOAT, UNDEF, UNDEF, R16_UINT, 2, 53, 1, 0), ROW(55, "D16_UNORM", D16_UNORM, UNDEF, D16_UNORM, UNDEF, 2, 53, 1, 0),
    ROW(56, "R16_UNORM", R16_UNORM, UNDEF, D16_UNORM, R16_UINT, 2, 53, 1, 0), ROW(57, "R16_UINT", R16_UINT, UNDEF, UNDEF, R16_UINT, 2, 53, 1, 2), ROW(58, "R16_SNORM", R16_SNORM, UNDEF, UNDEF, R16_UINT, 2, 53, 1, 0), ROW(59, "R16_SINT", R16_SINT, UNDEF, UNDEF, R16_UINT, 2, 53, 1, 1),
    ROW(60, "R8_TYPELESS", R8_UNORM, UNDEF, UNDEF, R8_UINT, 1, 60, 1, 0), ROW(61, "R8_UNORM", R8_UNORM, UNDEF, UNDEF, R8_UINT, 1, 60, 1, 0), ROW(62, "R8_UINT", R8_UINT, UNDEF, UNDEF, R8_UINT, 1, 60, 1, 2),
    ROW(63, "R8_SNORM", R8_SNORM, UNDEF, UNDEF, R8_UINT, 1, 60, 1, 0), ROW(64, "R8_SINT", R8_SINT, UNDEF, UNDEF, R8_UINT, 1, 60, 1, 1), SWZ(65, "A8_UNORM", R8_UNORM, UNDEF, UNDEF, R8_UINT, 1, 0, 1, 0, Z_, Z_, Z_, R_),
    ROW(67, "R9G9B9E5_SHAREDEXP", E5B9G9R9_UFLOAT_PACK32, UNDEF, UNDEF, R32_UINT, 4, 0, 3, 0),
    BLK(70, "BC1_TYPELESS", BC1_RGBA_UNORM_BLOCK, BC1_RGBA_SRGB_BLOCK, R32G32_UINT, 8, 70, 4), BLK(71, "BC1_UNORM", BC1_RGBA_UNORM_BLOCK, BC1_RGBA_SRGB_BLOCK, R32G32_UINT, 8, 70, 4), BLK(72, "BC1_UNORM_SRGB", BC1_RGBA_SRGB_BLOCK, BC1_RGBA_SRGB_BLOCK, R32G32_UINT, 8, 70, 4),
    BLK(73, "BC2_TYPELESS", BC2_UNORM_BLOCK, BC2_SRGB_BLOCK, R32G32B32A32_UINT, 16, 73, 4), BLK(74, "BC2_UNORM", BC2_UNORM_BLOCK, BC2_SRGB_BLOCK, R32G32B32A32_UINT, 16, 73, 4), BLK(75, "BC2_UNORM_SRGB", BC2_SRGB_BLOCK, BC2_SRGB_BLOCK, R32G32B32A32_UINT, 16, 73, 4),
    BLK(76, "BC3_TYPELESS", BC3_UNORM_BLOCK, BC3_SRGB_BLOCK, R32G32B32A32_UINT, 16, 76, 4), BLK(77, "BC3_UNORM", BC3_UNORM_BLOCK, BC3_SRGB_BLOCK, R32G32B32A32_UINT, 16, 76, 4), BLK(78, "BC3_UNORM_SRGB", BC3_SRGB_BLOCK, BC3_SRGB_BLOCK, R32G32B32A32_UINT, 16, 76, 4),
    BLK(79, "BC4_TYPELESS", BC4_UNORM_BLOCK, UNDEF, R32G32_UINT, 8, 79, 1), BLK(80, "BC4_UNORM", BC4_UNORM_BLOCK, UNDEF, R32G32_UINT, 8, 79, 1), BLK(81, "BC4_SNORM", BC4_SNORM_BLOCK, UNDEF, R32G32_UINT, 8, 79, 1),
    BLK(82, "BC5_TYPELESS", BC5_UNORM_BLOCK, UNDEF, R32G32B32A32_UINT, 16, 82, 2), BLK(83, "BC5_UNORM", BC5_UNORM_BLOCK, UNDEF, R32G32B32A32_UINT, 16, 82, 2), BLK(84, "BC5_SNORM", BC5_SNORM_BLOCK, UNDEF, R32G32B32A32_UINT, 16, 82, 2),
    ROW(85, "B5G6R5_UNORM", R5G6B5_UNORM_PACK16, UNDEF, UNDEF, R16_UINT, 2, 0, 3, 0), ROW(86, "B5G5R5A1_UNORM", A1R5G5B5_UNORM_PACK16, UNDEF, UNDEF, R16_UINT, 2, 0, 4, 0),
    ROW(87, "B8G8R8A8_UNORM", B8G8R8A8_UNORM, B8G8R8A8_SRGB, UNDEF, R32_UINT, 4, 90, 4, 0), SWZ(88, "B8G8R8X8_UNORM", B8G8R8A8_UNORM, B8G8R8A8_SRGB, UNDEF, R32_UINT, 4, 92, 3, 0, I_, I_, I_, O_),
    ROW(89, "R10G10B10_XR_BIAS_A2_UNORM", A2B10G10R10_UNORM_PACK32, UNDEF, UNDEF, R32_UINT, 4, 23, 4, 0), ROW(90, "B8G8R8A8_TYPELESS", B8G8R8A8_UNORM, B8G8R8A8_SRGB, UNDEF, R32_UINT, 4, 90, 4, 0), ROW(91, "B8G8R8A8_UNORM_SRGB", B8G8R8A8_SRGB, B8G8R8A8_SRGB, UNDEF, R32_UINT, 4, 90, 4, 0),
    SWZ(92, "B8G8R8X8_TYPELESS", B8G8R8A8_UNORM, B8G8R8A8_SRGB, UNDEF, R32_UINT, 4, 92, 3, 0, I_, I_, I_, O_), SWZ(93, "B8G8R8X8_UNORM_SRGB", B8G8R8A8_SRGB, B8G8R8A8_SRGB, UNDEF, R32_UINT, 4, 92, 3, 0, I_, I_, I_, O_),
    BLK(94, "BC6H_TYPELESS", BC6H_UFLOAT_BLOCK, UNDEF, R32G32B32A32_UINT, 16, 94, 3), BLK(95, "BC6H_UF16", BC6H_UFLOAT_BLOCK, UNDEF, R32G32B32A32_UINT, 16, 94, 3), BLK(96, "BC6H_SF16", BC6H_SFLOAT_BLOCK, UNDEF, R32G32B32A32_UINT, 16, 94, 3),
    BLK(97, "BC7_TYPELESS", BC7_UNORM_BLOCK, BC7_SRGB_BLOCK, R32G32B32A32_UINT, 16, 97, 4), BLK(98, "BC7_UNORM", BC7_UNORM_BLOCK, BC7_SRGB_BLOCK, R32G32B32A32_UINT, 16, 97, 4), BLK(99, "BC7_UNORM_SRGB", BC7_SRGB_BLOCK, BC7_SRGB_BLOCK, R32G32B32A32_UINT, 16, 97, 4),
    ROW(115, "B4G4R4A4_UNORM", A4R4G4B4_UNORM_PACK16, UNDEF, UNDEF, R16_UINT, 2, 0, 4, 0), ROW(191, "A4B4G4R4_UNORM", R4G4B4A4_UNORM_PACK16, UNDEF, UNDEF, R16_UINT, 2, 0, 4, 0),
};
static bool fmt_can(Dev *d, VkFormat f, VkFormatFeatureFlags need) { VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 }; d->vkGetPhysicalDeviceFormatProperties2(d->phys, f, &p); return (p.formatProperties.optimalTilingFeatures & need) == need; }
static void formats_patch(Dev *d) { // GPU của máy thiếu dạng nào thì đổi sang dạng gần nhất đủ rộng hơn
    if (!fmt_can(d, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) for (int i = 44; i <= 47; i++) formats[i].vk = formats[i].depth = VK_FORMAT_D32_SFLOAT_S8_UINT;
    if (!fmt_can(d, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) for (int i = 19; i <= 22; i++) formats[i].vk = formats[i].depth = VK_FORMAT_D24_UNORM_S8_UINT;
    if (!fmt_can(d, VK_FORMAT_A4R4G4B4_UNORM_PACK16, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) { formats[115].vk = VK_FORMAT_B4G4R4A4_UNORM_PACK16; memcpy(formats[115].swizzle, (u8[4]){ G_, R_, AA_, B_ }, 4); } // cùng 16 bit, chỉ khác tên kênh
    if (!fmt_can(d, VK_FORMAT_R4G4B4A4_UNORM_PACK16, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) { formats[191].vk = VK_FORMAT_B4G4R4A4_UNORM_PACK16; memcpy(formats[191].swizzle, (u8[4]){ B_, G_, R_, AA_ }, 4); }
}
const DxFmt *dx_format(u32 dxgi) { return dxgi < LEN(formats) && formats[dxgi].vk ? &formats[dxgi] : NULL; }
u32 dx_format_of(VkFormat f) {
    if (!f) return 0;
    for (int pass = 0; pass < 2; pass++) for (u32 i = 1; i < LEN(formats); i++) if (formats[i].vk == f && (pass || (formats[i].typeless != i && !formats[i].swizzle[0]))) return i;
    return 0;
}
u64 dx_row_pitch(const DxFmt *f, u32 w) { return (u64)((w + f->bw - 1u) / f->bw) * f->bytes; }
u64 dx_slice_size(const DxFmt *f, u32 w, u32 h) { return dx_row_pitch(f, w) * ((h + f->bh - 1u) / f->bh); }

#define CC(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
static const struct { u32 d3d; u16 dxgi, vk; u8 swizzle[4]; } nine[] = { // vk 0: lấy theo dxgi
    { 21, 87, 0, { 0 } }, { 22, 88, 0, { I_, I_, I_, O_ } }, { 23, 85, 0, { 0 } }, { 24, 86, 0, { I_, I_, I_, O_ } }, { 25, 86, 0, { 0 } }, { 26, 115, 0, { 0 } }, { 30, 115, 0, { I_, I_, I_, O_ } }, { 28, 65, 0, { Z_, Z_, Z_, R_ } },
    { 31, 24, 0, { 0 } }, { 32, 28, 0, { 0 } }, { 33, 28, 0, { I_, I_, I_, O_ } }, { 34, 35, 0, { R_, G_, O_, O_ } }, { 35, 0, VK_FORMAT_A2R10G10B10_UNORM_PACK32, { 0 } }, { 36, 11, 0, { 0 } },
    { 50, 61, 0, { R_, R_, R_, O_ } }, { 51, 49, 0, { R_, R_, R_, G_ } }, { 52, 0, VK_FORMAT_R4G4_UNORM_PACK8, { G_, G_, G_, R_ } }, { 81, 56, 0, { R_, R_, R_, O_ } },
    { 60, 51, 0, { R_, G_, O_, O_ } }, { 63, 31, 0, { 0 } }, { 64, 37, 0, { R_, G_, O_, O_ } }, { 110, 13, 0, { 0 } },
    { 111, 54, 0, { R_, O_, O_, O_ } }, { 112, 34, 0, { R_, G_, O_, O_ } }, { 113, 10, 0, { 0 } }, { 114, 41, 0, { R_, O_, O_, O_ } }, { 115, 16, 0, { R_, G_, O_, O_ } }, { 116, 2, 0, { 0 } },
    { 70, 55, 0, { 0 } }, { 80, 55, 0, { 0 } }, { 71, 40, 0, { 0 } }, { 82, 40, 0, { 0 } }, { 84, 40, 0, { 0 } }, { 73, 45, 0, { 0 } }, { 75, 45, 0, { 0 } }, { 77, 45, 0, { 0 } }, { 79, 45, 0, { 0 } }, { 83, 20, 0, { 0 } },
    { 101, 57, 0, { 0 } }, { 102, 42, 0, { 0 } },
    { CC('D', 'X', 'T', '1'), 71, 0, { 0 } }, { CC('D', 'X', 'T', '2'), 74, 0, { 0 } }, { CC('D', 'X', 'T', '3'), 74, 0, { 0 } }, { CC('D', 'X', 'T', '4'), 77, 0, { 0 } }, { CC('D', 'X', 'T', '5'), 77, 0, { 0 } },
    { CC('A', 'T', 'I', '1'), 80, 0, { R_, R_, R_, O_ } }, { CC('A', 'T', 'I', '2'), 83, 0, { G_, R_, O_, O_ } }, { CC('B', 'C', '4', 'U'), 80, 0, { R_, R_, R_, O_ } }, { CC('B', 'C', '5', 'U'), 83, 0, { G_, R_, O_, O_ } }, // ATI2 để kênh Y trước
    { CC('I', 'N', 'T', 'Z'), 45, 0, { R_, R_, R_, R_ } }, { CC('R', 'A', 'W', 'Z'), 45, 0, { R_, R_, R_, R_ } }, { CC('D', 'F', '2', '4'), 45, 0, { R_, R_, R_, R_ } }, { CC('D', 'F', '1', '6'), 55, 0, { R_, R_, R_, R_ } },
    { CC('N', 'U', 'L', 'L'), 87, 0, { 0 } }, // đích vẽ không bao giờ được đọc
};
VkFormat d3d9_format(u32 d3dfmt, u32 *dxgi) {
    if (dxgi) *dxgi = 0;
    for (u32 i = 0; i < LEN(nine); i++) if (nine[i].d3d == d3dfmt) {
        if (dxgi) *dxgi = nine[i].dxgi;
        if (nine[i].vk) return (VkFormat)nine[i].vk;
        const DxFmt *f = dx_format(nine[i].dxgi);
        return f ? f->vk : VK_FORMAT_UNDEFINED;
    }
    return VK_FORMAT_UNDEFINED;
}
void d3d9_swizzle(u32 d3dfmt, u8 out[4]) {
    memset(out, 0, 4);
    for (u32 i = 0; i < LEN(nine); i++) if (nine[i].d3d == d3dfmt) {
        const DxFmt *f = dx_format(nine[i].dxgi);
        memcpy(out, nine[i].swizzle, 4);
        if (nine[i].dxgi == 115 && f && f->swizzle[0]) for (int k = 0; k < 4; k++) out[k] = out[k] == O_ ? O_ : f->swizzle[k];
        return;
    }
}

// ==== đưa ảnh ra cửa sổ ====
// Hai đường. Có cửa sổ thật của máy: swapchain của driver, GPU chép thẳng. Không có: GPU chép về bộ đệm CPU đọc nhanh,
// một luồng riêng chờ GPU xong, đổi màu rồi gui_present_image và giữ nhịp. Nơi gọi chỉ phải đứng lại khi đã có đủ số khung xếp hàng.
enum { FRAMES = 4, DEPTH = 3, IMAGES = 8 }; // DEPTH: số khung bay cùng lúc khi không bật thêm khung đệm (nhip.dem)
static int depth_of(int wanted) { const int n = frame_depth(wanted); return n < 1 ? 1 : n > FRAMES ? FRAMES : n; }
typedef struct {
    VkCommandPool pool; VkCommandBuffer cmd; VkFence fence;
    VkBuffer buf; GpuMem mem; u64 room;
    VkFormat fmt; u32 w, h; int interval;
    bool busy; VkSemaphore got;                          // got: báo ảnh swapchain đã sẵn sàng
} Frame;
typedef struct {
    VkPipeline pipe;
    VkPipelineLayout layout;
    VkDescriptorSetLayout bindings;
    VkDescriptorPool pool;
    VkDescriptorSet set[FRAMES];
    VkSampler sampler;
    VkImageView src[FRAMES], dst[IMAGES];
    bool failed;
    VkFormat checked;
} Net;
typedef struct {
    u32 at;
    Picture area;
    int interval;
    u64 time, period;
    u32 middle;
    bool compute, missed, throttled;
} FluidJob;
// Independent of the output surface and dimensions. Keep only this small
// program across surface churn. Never keep its frame buffers or history.
typedef struct {
    VkDescriptorSetLayout bindings;
    VkPipelineLayout layout;
    VkPipeline pipe;
} FluidProgram;
typedef struct {
    FluidJob jobs[FRAMES];
    Frame stats[FRAMES];
    VkBuffer buf;
    GpuMem mem;
    VkDescriptorPool pool;
    VkDescriptorSet set[FRAMES];
    VkQueryPool query;
    u32 bits, depth, width, height;
    u64 previous, gap;
    u32 expensive;
    _Atomic u32 skip;
    _Atomic u64 refresh;
} FluidGpu;
struct Swap {
#ifdef __ANDROID__
    struct NpSession *np;
#endif
    Net net;
    _Atomic bool scrgb;
    int frame_mode;
    bool drawable, variable_extent, filtered;
    VkFormat fallback_gamma;
    u32 logged_w, logged_h, output_w, output_h, virtual_w, virtual_h;
    Dev *d; u64 hwnd;
    Frame f[FRAMES];
    pthread_mutex_t m; pthread_cond_t cv;
    u64 head, tail; bool threaded, quit, gone; VkResult lost; // head: khung sẽ nộp kế tiếp, tail: khung cũ nhất chưa hiện
    u32 *px; size_t px_n; u64 due; void (*told)(void *); void *who;
    // đường swapchain của driver
    Man man;
    FluidMeter fluid;
    u64 fluid_reported;
    FluidGpu *fm;
    FluidProgram fluid_program;
    bool requested, copy_warned;
    _Atomic bool fm_stale;
    void *window; bool native; VkSurfaceKHR surface; VkSwapchainKHR chain; VkImage img[IMAGES]; VkSemaphore done[IMAGES]; u32 img_n, cw, ch; VkFormat cfmt; int cinterval; bool clinear, stale; VkSurfaceTransformFlagBitsKHR cturn; VkImage mid; GpuMem midmem; // clinear: ảnh nguồn đọc ra ánh sáng tuyến tính, nên đích phải là dạng sRGB. mid: ảnh sRGB trung gian khi surface không có dạng đó
};

static u8 *half_srgb; // số thực 16 bit tuyến tính -> 8 bit sRGB
static pthread_once_t half_once = PTHREAD_ONCE_INIT;
static void half_make(void) {
    half_srgb = calloc(1, 65536);
    for (u32 i = 1; half_srgb && i < 0x7c01; i++) {
        const int e = (int)(i >> 10); const float m = (float)(i & 1023) / 1024.f, v = e ? ldexpf(1 + m, e - 15) : ldexpf(m, -14);
        half_srgb[i] = v >= 1 ? 255 : (u8)((v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f) * 255 + 0.5f);
    }
}
static u32 show_bytes(VkFormat f) { // cỡ điểm ảnh của những dạng mà to_bgrx hiểu, 0 nếu không
    switch ((int)f) {
    case VF(B8G8R8A8_UNORM): case VF(B8G8R8A8_SRGB): case VF(R8G8B8A8_UNORM): case VF(R8G8B8A8_SRGB): case VF(A2B10G10R10_UNORM_PACK32): case VF(A2R10G10B10_UNORM_PACK32): return 4;
    case VF(R5G6B5_UNORM_PACK16): case VF(A1R5G5B5_UNORM_PACK16): return 2;
    case VF(R16G16B16A16_SFLOAT): return 8;
    default: return 0;
    }
}
static const u32 *to_bgrx(VkFormat f, const void *src, u32 *restrict o, size_t n) { // vòng lặp phẳng để trình dịch tự dùng NEON, SSE
    const u32 *a = src; const u16 *s = src;
    switch ((int)f) {
    case VF(B8G8R8A8_UNORM): case VF(B8G8R8A8_SRGB): return a;
    case VF(R8G8B8A8_UNORM): case VF(R8G8B8A8_SRGB): for (size_t i = 0; i < n; i++) { u32 v = a[i]; o[i] = (v & 0xff00ff00u) | (v & 0xff) << 16 | (v >> 16 & 0xff); } break;
    case VF(A2B10G10R10_UNORM_PACK32): for (size_t i = 0; i < n; i++) { u32 v = a[i]; o[i] = (v >> 2 & 0xff) << 16 | (v >> 12 & 0xff) << 8 | (v >> 22 & 0xff) | 0xff000000u; } break;
    case VF(A2R10G10B10_UNORM_PACK32): for (size_t i = 0; i < n; i++) { u32 v = a[i]; o[i] = (v >> 22 & 0xff) << 16 | (v >> 12 & 0xff) << 8 | (v >> 2 & 0xff) | 0xff000000u; } break;
    case VF(R5G6B5_UNORM_PACK16): for (size_t i = 0; i < n; i++) { u32 v = s[i], r = v >> 11, g = v >> 5 & 63, b = v & 31; o[i] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) | 0xff000000u; } break;
    case VF(A1R5G5B5_UNORM_PACK16): for (size_t i = 0; i < n; i++) { u32 v = s[i], r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; o[i] = (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) | 0xff000000u; } break;
    case VF(R16G16B16A16_SFLOAT):
        pthread_once(&half_once, half_make);
        if (half_srgb) for (size_t i = 0; i < n; i++, s += 4) o[i] = (u32)half_srgb[s[0]] << 16 | (u32)half_srgb[s[1]] << 8 | half_srgb[s[2]] | 0xff000000u;
        break;
    default: return NULL;
    }
    return o;
}
// Một lô nặng quá dài có thể làm driver Mali không bao giờ ra khỏi vkQueueSubmit2 (gặp ở lô 116 command buffer, 116 pass, 85 ảnh đổi trạng thái; GPU lúc đó
// rảnh). Cùng bản đó, VIGIL_LO_GPU=1000 thì kẹt, chia 16 thì qua. Lô nhiều command buffer mà nhẹ (ep11, ep12) không kẹt, nên có vẻ là hết chỗ trong hàng đợi
// phần cứng: đoán, chưa có mã driver để chắc. Chia ra thì rào chắn vẫn đúng: chúng tính theo thứ tự nộp trong hàng đợi, không theo lô. Chờ semaphore chỉ có
// tác dụng trong lô mang nó, nên phần nào cũng chờ lại (timeline chờ bao nhiêu lần cũng được).
// Giữ nguyên ranh giới các lô thật (có thể có lượt vẽ tạm dừng rồi nối tiếp).
static VkResult submit_marked(Dev *d, VkQueue q, const VkSubmitInfo2 *i, VkFence fence, const VkCommandBuffer *markers, bool first, bool last) {
    if (!markers) return d->vkQueueSubmit2(q, 1, i, fence);
    VkCommandBufferSubmitInfo cb[2] = {
        { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = markers[0] },
        { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = markers[1] }
    };
    VkSubmitInfo2 batch[3] = {
        { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = cb,
          .waitSemaphoreInfoCount = i->waitSemaphoreInfoCount, .pWaitSemaphoreInfos = i->pWaitSemaphoreInfos },
        *i,
        { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = cb + 1 }
    };
    return d->vkQueueSubmit2(q, 1u + first + last, batch + !first, fence);
}
static VkResult submit_parts(Dev *d, VkQueue q, const VkSubmitInfo2 *i, VkFence fence, const VkCommandBuffer *markers) {
    static _Atomic u32 most; u32 most_ = atomic_load(&most); if (!most_) { const char *e = getenv("VIGIL_LO_GPU"); const int v = e ? atoi(e) : 0; atomic_store(&most, most_ = v > 0 ? (u32)v : 16); } // VIGIL_LO_GPU: để dò lỗi
    const u32 n = i->commandBufferInfoCount; if (n <= most_) return submit_marked(d, q, i, fence, markers, true, true);
    for (u32 at = 0;; at += most_) {
        const bool last = n - at <= most_; VkSubmitInfo2 p = *i; p.pCommandBufferInfos += at; p.commandBufferInfoCount = last ? n - at : most_;
        if (!last) p.signalSemaphoreInfoCount = 0;
        const VkResult r = submit_marked(d, q, &p, last ? fence : VK_NULL_HANDLE, markers, !at, last); if (r || last) return r;
    }
}
#include "gpu_time.inc"
static VkResult submit(Dev *d, VkCommandBuffer cmd, VkSemaphore wait, VkSemaphore signal, VkFence fence, bool draw, VkSemaphore extra_wait, VkSemaphore extra_signal) {
    VkCommandBufferSubmitInfo c = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cmd };
    VkSemaphoreSubmitInfo w = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = wait, .stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT }, g = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = signal, .stageMask = opt_on(OPT_GPU_BARRIER) ? VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT };
    if (draw) {
        w.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        g.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    }
    VkSubmitInfo2 i = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .waitSemaphoreInfoCount = wait != VK_NULL_HANDLE, .pWaitSemaphoreInfos = &w, .commandBufferInfoCount = 1, .pCommandBufferInfos = &c, .signalSemaphoreInfoCount = signal != VK_NULL_HANDLE, .pSignalSemaphoreInfos = &g };
    VkSemaphoreSubmitInfo waits[2], signals[2];
    if (extra_wait) {
        waits[0] = waits[1] = w;
        waits[1].semaphore = extra_wait;
        waits[1].stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        g.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        signals[0] = signals[1] = g;
        signals[1].semaphore = extra_signal;
        i.waitSemaphoreInfoCount = i.signalSemaphoreInfoCount = 2;
        i.pWaitSemaphoreInfos = waits;
        i.pSignalSemaphoreInfos = signals;
    }
    pthread_mutex_lock(&d->queue_mu); VkResult r = d->vkQueueSubmit2(d->queue, 1, &i, fence); pthread_mutex_unlock(&d->queue_mu);
    return r;
}
static VkImageMemoryBarrier2 turn(VkImage i, VkImageLayout a, VkImageLayout b, bool to_copy, bool dst) { // to_copy: trước lúc chép
    const VkAccessFlags2 x = dst ? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_TRANSFER_READ_BIT; const VkPipelineStageFlags2 all = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, copy = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    // Trong lệnh trình khung, thứ tự với bên ngoài đã do semaphore ở tầng chép lo (ảnh của surface), hoặc nơi gọi đã đưa ảnh sang TRANSFER_SRC. Chỉ layout lạ mới phải chờ mọi tầng.
    const bool own = opt_on(OPT_GPU_BARRIER) && (to_copy ? a : b) != VK_IMAGE_LAYOUT_GENERAL && ((to_copy && (a == VK_IMAGE_LAYOUT_UNDEFINED || a == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)) || (!to_copy && b == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR && dst));
    if (own) opt_count(OPT_GPU_BARRIER, 0);
    return (VkImageMemoryBarrier2){ .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = to_copy && !own ? all : copy, .srcAccessMask = to_copy ? own ? a == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_MEMORY_WRITE_BIT : x,
        .dstStageMask = to_copy || own ? copy : all, .dstAccessMask = to_copy ? x : own ? 0 : VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, .oldLayout = a, .newLayout = b,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = i, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
}
static bool still(VkImageLayout l) { return opt_on(OPT_GPU_BARRIER) && l == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; } // ảnh nguồn đã sẵn sàng để chép và giữ nguyên layout: khỏi rào chắn
static void barriers(Dev *d, VkCommandBuffer c, const VkImageMemoryBarrier2 *m, u32 n, const VkMemoryBarrier2 *g) {
    VkDependencyInfo i = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = g != NULL, .pMemoryBarriers = g, .imageMemoryBarrierCount = n, .pImageMemoryBarriers = m };
    d->vkCmdPipelineBarrier2(c, &i);
}
// Native presentation owns these slots. A latency wait and the next present
// may both visit a slot. Retire each submission once, even if depth changes.
static VkResult frame_retire(Dev *d, Frame *f) {
    if (!f || !f->busy) return VK_SUCCESS;
    VkResult r = d->vkWaitForFences(d->h, 1, &f->fence, VK_TRUE, UINT64_MAX);
    if (!r) r = d->vkResetFences(d->h, 1, &f->fence);
    if (!r) f->busy = false;
    return r;
}
static VkResult frame_init(Dev *d, Frame *f) {
    VkResult r = 0;
    if (!f->pool) {
        VkCommandPoolCreateInfo p = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = d->family };
        VkCommandPool pool; VkCommandBuffer cmd; VkFence fence;
        if ((r = d->vkCreateCommandPool(d->h, &p, NULL, &pool))) return r;
        VkCommandBufferAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 };
        VkFenceCreateInfo n = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        if ((r = d->vkAllocateCommandBuffers(d->h, &a, &cmd)) ||
            (r = d->vkCreateFence(d->h, &n, NULL, &fence))) {
            d->vkDestroyCommandPool(d->h, pool, NULL);
            return r;
        }
        f->pool = pool; f->cmd = cmd; f->fence = fence;
    }
    if ((r = d->vkResetCommandPool(d->h, f->pool, 0))) return r;
    VkCommandBufferBeginInfo b = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    return d->vkBeginCommandBuffer(f->cmd, &b);
}
static VkResult frame_room_usage(Dev *d, Frame *f, u64 need, VkBufferUsageFlags extra) {
    if (f->room >= need && need > f->room / 4) return 0;
    if (f->buf) { d->vkDestroyBuffer(d->h, f->buf, NULL); gpu_free(d, &f->mem); f->buf = VK_NULL_HANDLE; f->room = 0; }
    VkBufferCreateInfo b = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = need, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | extra };
    VkResult r = d->vkCreateBuffer(d->h, &b, NULL, &f->buf);
    if (r) { f->buf = 0; return r; }
    VkBufferMemoryRequirementsInfo2 i = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = f->buf }; VkMemoryRequirements2 q = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetBufferMemoryRequirements2(d->h, &i, &q);
    if (!gpu_alloc(d, &q.memoryRequirements, MEM_READBACK, true, false, VK_NULL_HANDLE, VK_NULL_HANDLE, &f->mem)) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    VkBindBufferMemoryInfo w = { .sType = VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO, .buffer = f->buf, .memory = f->mem.mem, .memoryOffset = f->mem.off };
    if ((r = d->vkBindBufferMemory2(d->h, 1, &w))) return r;
    f->room = need;
    return 0;
}
static void sleep_until(u64 t) { struct timespec w = { (time_t)(t / 1000000000), (long)(t % 1000000000) }; while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &w, NULL) == EINTR) {} }
static bool pacing(int interval) {
    static int shot = -1; if (shot < 0) shot = getenv("VIGIL_SHOT") != NULL;
    return interval > 0 && !shot;
}
static void pace(int interval) {
    if (!pacing(interval)) return;
    const i64 t = (i64)now_ns(), at = frame_next_time(t, 16666667ll * interval); if (at > t && at - t < 1000000000) sleep_until((u64)at);
}
_Atomic int vigil_metric_api;
static _Atomic u64 fluid_sent, fluid_generated_count;
u64 fluid_generated_total(void);
u64 fluid_generated_total(void) { return atomic_load(&fluid_generated_count); }
u64 fluid_submitted(void);
static void frame_show(Swap *s, Frame *f) { // chạy trên luồng trình; khung này không ai khác đụng tới
    Dev *d = s->d; VkResult r = d->vkWaitForFences(d->h, 1, &f->fence, 1, ~0ull);
    if (r) { pthread_mutex_lock(&s->m); s->lost = r; pthread_mutex_unlock(&s->m); return; }
    d->vkResetFences(d->h, 1, &f->fence);
    if (!f->mem.coherent) { VkMappedMemoryRange g = { .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = f->mem.mem, .offset = f->mem.off, .size = f->mem.size }; d->vkInvalidateMappedMemoryRanges(d->h, 1, &g); }
    const size_t n = (size_t)f->w * f->h;
    if (s->px_n < n) { free(s->px); s->px = malloc(n * 4); s->px_n = s->px ? n : 0; }
    const u32 *px = s->px ? to_bgrx(f->fmt, f->mem.map, s->px, n) : NULL;
    pace(f->interval);
    if (px) {
        if (!gui_present_image(s->hwnd, px, (int)f->w, (int)f->h, (int)f->w * 4))
            __atomic_store_n(&s->gone, true, __ATOMIC_RELAXED);
        else if (image_level[IMAGE_FLUID] == 2) atomic_fetch_add(&fluid_sent,1);
    }
    if (f->interval > 0) { // 60 khung mỗi giây, mốc cộng dồn để sai số không tích lại
        const u64 t = now_ns();
        if (s->due > t) sleep_until(s->due); else s->due = t;
        s->due += 16666667ull * (u64)f->interval;
    }
}
static void fluid_show(Swap *s);
static void show_next(Swap *s) { // có ít nhất một khung đang chờ
    if (s->fm) fluid_show(s);
    else frame_show(s, &s->f[s->tail % FRAMES]);
    if (s->told) s->told(s->who);
    pthread_mutex_lock(&s->m);
    if (!s->fm) s->f[s->tail % FRAMES].busy = false;
    s->tail++;
    pthread_cond_broadcast(&s->cv);
    pthread_mutex_unlock(&s->m);
}
static void show_loop(void *arg) {
    Swap *s = arg;
    for (;;) {
        pthread_mutex_lock(&s->m);
        while (s->head == s->tail && !s->quit) pthread_cond_wait(&s->cv, &s->m);
        const bool stop = s->head == s->tail;
        if (stop) { s->threaded = false; pthread_cond_broadcast(&s->cv); pthread_mutex_unlock(&s->m); return; }
        pthread_mutex_unlock(&s->m);
        show_next(s);
    }
}
static void wait_room(Swap *s, u64 most) { // chờ tới khi còn không quá most khung đang bay
    pthread_mutex_lock(&s->m);
    while (s->head - s->tail > most && s->threaded) pthread_cond_wait(&s->cv, &s->m);
    pthread_mutex_unlock(&s->m);
    if (!s->threaded) while (s->head - s->tail > most) show_next(s);
}

// ---- đường swapchain của driver ----
#define IFN(n) ((PFN_##n)gipa(s->d->inst, #n))
static bool window_open(Swap *s) {
    static int force = -1;
    if (force < 0) { const char *e = getenv("VIGIL_VK_WSI"); force = e && !strcmp(e, "driver"); } // chỉ để thử đường này trên máy không có màn hình
    if (!have_surface || !s->d->vkCreateSwapchainKHR || !(gui_native_window || force)) return false;
    void *f; VkResult r = VK_ERROR_INITIALIZATION_FAILED; VkBool32 can = 0;
#ifdef __ANDROID__
    s->window = gui_native_window ? gui_native_window(s->hwnd) : NULL;
    struct { u32 type; const void *next; u32 flags; void *window; } i = { 1000008000, NULL, 0, s->window }; // VkAndroidSurfaceCreateInfoKHR
    f = s->window ? (void *)gipa(s->d->inst, "vkCreateAndroidSurfaceKHR") : NULL;
#else
    if (!force) return false; // Linux: chỉ có surface không hình
    VkHeadlessSurfaceCreateInfoEXT i = { .sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT };
    f = (void *)gipa(s->d->inst, "vkCreateHeadlessSurfaceEXT");
#endif
    if (f) r = ((VkResult(VKAPI_PTR *)(VkInstance, const void *, const void *, VkSurfaceKHR *))f)(s->d->inst, &i, NULL, &s->surface);
    if (r) { log_api("vkCreateSurface: %d, chép khung qua CPU", r); s->surface = VK_NULL_HANDLE; if (s->window && gui_native_release) gui_native_release(); return false; }
    if (IFN(vkGetPhysicalDeviceSurfaceSupportKHR)(s->d->phys, s->d->family, s->surface, &can) || !can) { IFN(vkDestroySurfaceKHR)(s->d->inst, s->surface, NULL); s->surface = VK_NULL_HANDLE; if (s->window && gui_native_release) gui_native_release(); return false; }
    return s->native = true;
}
#include "d3d_net.inc"
#ifdef __ANDROID__
#include "d3d_npu.inc"
#endif

// Đích trung gian không có surface. View sống cùng bản ghi lệnh.
void swap_filtered(Swap *s, bool filtered) { if (s) s->filtered = filtered; }
void scene_filter_free(Swap *s) {
    if (s) { net_drop(s->d,&s->net); free(s); }
}
Swap *scene_filter_new(Dev *d, VkImage src, VkImage dst, VkFormat fmt, u32 w, u32 h, int mode) {
    Swap *s = calloc(1,sizeof *s);
    if (!s) return NULL;
    s->d = d; s->drawable = true; s->cw = w; s->ch = h;
    s->cfmt = fmt; s->img[0] = dst; s->img_n = 1;
    if (net_prepare(s,src,fmt,true,1,mode)) return s;
    scene_filter_free(s);
    return NULL;
}
void scene_filter_draw(Swap *s, VkCommandBuffer cmd, VkImage src, int mode) {
    Frame f = { .cmd = cmd };
    Picture area = {0,0,s->cw,s->ch,s->cw,s->ch};
    net_draw(s,&f,0,src,VK_IMAGE_LAYOUT_GENERAL,false,image_level[IMAGE_NET],mode,area,true);
}
static bool man_read(Swap *s) {
    Man *m = &s->man;
    if (!man_past || !man_cycle) return false;
    if (!m->refresh || !(m->id % 60)) {
        VkRefreshCycleDurationGOOGLE v;
        if (vet_check(man_cycle(s->d->h, s->chain, &v), "refresh") || !v.refreshDuration || v.refreshDuration > 100000000) {
            m->last = m->refresh = 0;
            return false;
        }
        if (v.refreshDuration != m->refresh) m->last = 0;
        m->refresh = v.refreshDuration;
    }
    VkPastPresentationTimingGOOGLE v[32];
    u32 count = LEN(v);
    if (vet_check(man_past(s->d->h, s->chain, &count, v), "timing") < 0) { m->last = 0; return false; }
    for (u32 j = 0; j < count; ++j) {
        u64 t = v[j].actualPresentTime;
        if (t <= m->last) continue;
        FluidWindow *shown = fluid_window(&s->fluid, t);
        if (shown) ++shown->displayed;
        if (m->last) man_sample(t - m->last, m->refresh);
        m->last = t;
    }
    return true;
}
static bool chain_moved(Swap *s);
#include "d3d_fluid.inc"
static void chain_drop(Swap *s, bool whole) {
    if (s->fm) fluid_stop(s);
    if (s->chain && s->man.id) man_read(s);
    s->man = (Man){0};
    Dev *d = s->d;
    if (s->chain) { pthread_mutex_lock(&d->queue_mu); d->vkQueueWaitIdle(d->queue); pthread_mutex_unlock(&d->queue_mu); net_drop(d, &s->net); d->vkDestroySwapchainKHR(d->h, s->chain, NULL); s->chain = VK_NULL_HANDLE; }
#ifdef __ANDROID__
    np_drop(s);
#endif
    fluid_destroy(s);
    if (!s->requested) fluid_program_drop(s);
    for (u32 i = 0; i < s->img_n; i++) if (s->done[i]) { d->vkDestroySemaphore(d->h, s->done[i], NULL); s->done[i] = VK_NULL_HANDLE; }
    s->img_n = 0;
    if (s->mid) { d->vkDestroyImage(d->h, s->mid, NULL); gpu_free(d, &s->midmem); s->mid = VK_NULL_HANDLE; }
    if (whole && s->surface) { IFN(vkDestroySurfaceKHR)(d->inst, s->surface, NULL); s->surface = VK_NULL_HANDLE; }
    if (whole) { s->window = NULL; s->due = 0; }
}
static VkResult mid_make(Swap *s, u32 w, u32 h, VkFormat f) {
    Dev *d = s->d; VkImageCreateInfo i = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = f, .extent = { w, h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
    VkResult r = d->vkCreateImage(d->h, &i, NULL, &s->mid);
    if (r) { s->mid = VK_NULL_HANDLE; return r; }
    VkImageMemoryRequirementsInfo2 a = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = s->mid }; VkMemoryRequirements2 q = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetImageMemoryRequirements2(d->h, &a, &q);
    if (!gpu_alloc(d, &q.memoryRequirements, MEM_GPU, false, false, VK_NULL_HANDLE, VK_NULL_HANDLE, &s->midmem)) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    VkBindImageMemoryInfo b = { .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, .image = s->mid, .memory = s->midmem.mem, .memoryOffset = s->midmem.off };
    return d->vkBindImageMemory2(d->h, 1, &b);
}
// VK_SUBOPTIMAL_KHR: ảnh vẫn lên màn hình đúng, chỉ chưa phải cách nhanh nhất. Android trả nó ở MỌI khung khi máy đang xoay ngang mà ta để hệ thống xoay hộ.
// Làm lại swapchain phải chờ GPU rảnh hẳn, nên chỉ làm khi surface khác lúc dựng
static bool chain_moved(Swap *s) {
    VkSurfaceCapabilitiesKHR c; if (IFN(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)(s->d->phys, s->surface, &c)) return true;
    return c.currentTransform != s->cturn || (c.currentExtent.width != ~0u && (c.currentExtent.width != s->cw || c.currentExtent.height != s->ch));
}
static VkResult chain_make(Swap *s, u32 w, u32 h, int interval, bool linear) {
    Dev *d = s->d; VkSurfaceCapabilitiesKHR c; VkSurfaceFormatKHR f[64]; VkPresentModeKHR m[16]; u32 fn = 64, mn = 16; VkResult r;
    chain_drop(s, false);
    if ((r = IFN(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)(d->phys, s->surface, &c))) return r;
    if ((r = IFN(vkGetPhysicalDeviceSurfaceFormatsKHR)(d->phys, s->surface, &fn, f)) < 0 || (r = IFN(vkGetPhysicalDeviceSurfacePresentModesKHR)(d->phys, s->surface, &mn, m)) < 0) return r;
    if (!fn) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    VkSurfaceFormatKHR pick = f[0]; VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    for (u32 i = fn; i--;) if (f[i].format == VK_FORMAT_R8G8B8A8_UNORM || f[i].format == VK_FORMAT_B8G8R8A8_UNORM) pick = f[i];
    for (u32 i = fn; linear && i--;) if (f[i].format == VK_FORMAT_R8G8B8A8_SRGB || f[i].format == VK_FORMAT_B8G8R8A8_SRGB) pick = f[i];
    if (interval <= 0) { for (u32 i = 0; i < mn; i++) if (m[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) mode = m[i]; for (u32 i = 0; i < mn; i++) if (m[i] == VK_PRESENT_MODE_MAILBOX_KHR) mode = m[i]; }
    if (c.currentExtent.width != ~0u) { w = c.currentExtent.width; h = c.currentExtent.height; }
    if (!w || !h) return VK_NOT_READY;
    u32 n = c.minImageCount + 1 > 3 ? c.minImageCount + 1 : 3; if (c.maxImageCount && n > c.maxImageCount) n = c.maxImageCount;
    const u32 base_count = n;
    bool motion = s->requested && net_rgba(pick.format) && (c.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    if (motion) {
        n = c.minImageCount + 2*depth_of(DEPTH) - 1;
        if (n > IMAGES) n = IMAGES;
        if (c.maxImageCount && n > c.maxImageCount) n = c.maxImageCount;
        if (n < base_count) n = base_count;
    }
    VkSwapchainCreateInfoKHR i = { .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = s->surface, .minImageCount = n, .imageFormat = pick.format, .imageColorSpace = pick.colorSpace, .imageExtent = { w, h }, .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | (c.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT), .preTransform = c.supportedTransforms & 1 ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : c.currentTransform,
        .compositeAlpha = c.supportedCompositeAlpha & 1 ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, .presentMode = mode, .clipped = 1 };
    if (motion) i.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    r = d->vkCreateSwapchainKHR(d->h, &i, NULL, &s->chain);
    // Có surface báo không giới hạn nhưng không cấp nổi cả bộ ảnh.
    while (r && motion && i.minImageCount > base_count &&
           (r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY ||
            r == VK_ERROR_INITIALIZATION_FAILED)) {
        --i.minImageCount;
        r = d->vkCreateSwapchainKHR(d->h, &i, NULL, &s->chain);
    }
    if (r && motion) {
        i.minImageCount = base_count;
        i.imageUsage &= ~VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        motion = false;
        r = d->vkCreateSwapchainKHR(d->h, &i, NULL, &s->chain);
    }
    if (r) { s->chain = VK_NULL_HANDLE; return r; }
    s->img_n = IMAGES;
    if ((r = d->vkGetSwapchainImagesKHR(d->h, s->chain, &s->img_n, s->img))) return r == VK_INCOMPLETE ? VK_ERROR_INITIALIZATION_FAILED : r;
    VkSemaphoreCreateInfo g = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    for (u32 k = 0; k < s->img_n; k++) if ((r = d->vkCreateSemaphore(d->h, &g, NULL, &s->done[k]))) return r;
    const VkFormat gamma = pick.format == VK_FORMAT_R8G8B8A8_UNORM ? VK_FORMAT_R8G8B8A8_SRGB : pick.format == VK_FORMAT_B8G8R8A8_UNORM ? VK_FORMAT_B8G8R8A8_SRGB : VK_FORMAT_UNDEFINED;
    s->fallback_gamma = linear ? gamma : VK_FORMAT_UNDEFINED;
    s->logged_w = s->logged_h = 0;
    s->drawable = (i.imageUsage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) && pick.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    s->variable_extent = c.currentExtent.width == ~0u;
    s->cw = w; s->ch = h; s->cturn = c.currentTransform; s->cfmt = pick.format; s->cinterval = interval > 0; s->clinear = linear; s->stale = false;
    if (s->requested && (!motion || !fluid_make(s,s->img_n-c.minImageCount))) {
        fluid_destroy(s);
        fluid_program_drop(s);
        fprintf(stderr,"Vigil FluidMotion 2× -> 1×: thiếu bộ nhớ, định dạng, ảnh hoặc luồng trình (format=%d)\n",s->cfmt);
    }
    return 0;
}
extern _Atomic u32 mark_end __attribute__((weak)); void mark_put(const char *what, u64 a, u64 b) __attribute__((weak)); // dòng thời gian của nt_d3d12.c
#define MARK(what, a, b) do { if (&mark_end && __builtin_expect(atomic_load_explicit(&mark_end, memory_order_relaxed) != 0, 0)) mark_put(what, (u64)(a), (u64)(b)); } while (0)
static VkResult present_driver(Swap *s, VkImage src, VkImageLayout layout, VkFormat fmt, u32 w, u32 h, int interval, u32 ww, u32 wh, bool sampled, u32 samples) {
    bool requested = image_level[IMAGE_FLUID] == 2;
    if (requested != s->requested) { s->requested = requested; s->stale = true; }
    const u64 deep = (u64)depth_of(DEPTH);
    if (s->fm) {
        u32 depth = (u32)deep;
        if (depth > s->fm->depth) depth = s->fm->depth;
        wait_room(s,depth-1);
        if (s->fm_stale) s->stale = true;
    }
    const int level = s->filtered ? 0 : atomic_load_explicit(&image_level[IMAGE_NET], memory_order_relaxed);
    const int mode = image_level[IMAGE_OPTICS];
    const int ratio = mode >= 2 ? image_level[IMAGE_TILE] : 100;
    const bool upscale = !s->filtered && mode >= 3 && ratio < 100;
    if (ratio < 100 && ww == s->virtual_w && wh == s->virtual_h && s->output_w && s->output_h) {
        ww = s->output_w;
        wh = s->output_h;
    }
    int filter;
    Picture area;
    bool draw;
    Dev *d = s->d; Frame *f = &s->f[s->head % FRAMES]; VkResult r = 0; u32 at = 0;
    const bool linear = fmt == VK_FORMAT_R8G8B8A8_SRGB || fmt == VK_FORMAT_B8G8R8A8_SRGB || fmt == VK_FORMAT_R16G16B16A16_SFLOAT; // GPU tự đổi gamma khi chép giữa hai dạng, miễn đích cũng là sRGB
    Frame *o = s->head >= deep ? &s->f[(s->head - deep) % FRAMES] : NULL; const u64 t0 = now_ns();
    if ((r = frame_retire(d, o)) || (r = frame_retire(d, f))) return r;
    { u64 elapsed = now_ns() - t0; timing_wait(elapsed); frame_wait_gpu(elapsed); } MARK("trinh: het cho khung cu", deep, 0);
    // Allocate before acquiring. An allocation failure must not strand an
    // acquired image or leave its binary semaphore signalled on retry.
    if ((r = frame_init(d, f))) return r;
    if (!f->got) {
        VkSemaphore got;
        VkSemaphoreCreateInfo g = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        if ((r = d->vkCreateSemaphore(d->h, &g, NULL, &got))) return r;
        f->got = got;
    }
    for (int turn_ = 0;; turn_++) {
        if ((!s->chain || s->stale || ((level || ratio < 100 || requested) && s->variable_extent && (ww != s->cw || wh != s->ch)) || s->cinterval != (interval > 0) || s->clinear != linear) && (r = chain_make(s, ww, wh, interval, linear))) { chain_drop(s, false); return r == VK_NOT_READY ? 0 : r; } // làm dở thì bỏ hết, lần sau làm lại
        // Chuẩn bị trước khi nhận ảnh để lỗi cấp phát không bỏ lại semaphore đã báo.
        area = picture_fit(w, h, s->cw, s->ch, s->frame_mode);
        filter = upscale && (w < (u32)area.w || h < (u32)area.h) ? mode : 0;
        draw = (level || filter) && net_prepare(s, src, fmt, sampled, samples, filter);
#ifdef __ANDROID__
        int active=np_mode(draw && image_level[IMAGE_NPU] && net_rgba(fmt),level,filter,w,h,area.w,area.h);
        // Với nguồn sRGB, sampler nội suy trong không gian tuyến tính.
        if(active==NPU_OPTICS_LIGHT && linear) active=0;
        if(active || s->np) np_begin(s,src,layout,fmt,w,h,level,active);
#endif
        if (!draw && s->fallback_gamma && !s->mid) {
            if ((r = mid_make(s, s->cw, s->ch, s->fallback_gamma))) { chain_drop(s, false); return r; }
        }
        // Luồng trình cần tiến được để trả ảnh cho acquire.
        // An Android consumer can disappear while waiting for a free image.
        // Bound that wait and check ownership only on timeout, not per frame.
        const u64 acquire_ns = s->fm ? 5000000ull : gui_native_matches ? 33000000ull : ~0ull;
        for (;;) {
            r = d->vkAcquireNextImageKHR(d->h, s->chain, acquire_ns, f->got, VK_NULL_HANDLE, &at);
            if (r != VK_TIMEOUT && r != VK_NOT_READY) break;
            if (gui_native_matches && !gui_native_matches(s->window)) {
                r = VK_ERROR_SURFACE_LOST_KHR;
                break;
            }
            if (s->fm && s->fm_stale) { r = VK_ERROR_OUT_OF_DATE_KHR; break; }
            if (!s->fm && !gui_native_matches) break;
        }
        MARK("trinh: co anh man hinh", at, s->img_n);
        if (r == VK_SUBOPTIMAL_KHR) r = 0; // vkQueuePresentKHR cũng sẽ báo; xét một lần ở đó
        if (r != VK_ERROR_OUT_OF_DATE_KHR || turn_) break;
        s->stale = true;
    }
    if (r) return r;
#ifdef __ANDROID__
    if(s->np && !s->np->disabled && s->np->measured[s->head%FRAMES])
        np_stamp(s->np,f->cmd,4*(s->head%FRAMES));
#endif
    if (draw) net_draw(s, f, at, src, layout, linear, level, filter, area, false);
    if (ratio < 100 && (s->logged_w != w || s->logged_h != h)) {
        log_api("Vigil Optics %d: %ux%u -> %ux%u, RCAS %d", draw ? filter : 2, w, h, s->cw, s->ch, draw ? level : 0);
        s->logged_w = w; s->logged_h = h;
    }
    if ((level || filter) && !draw) {
        static atomic_flag warned = ATOMIC_FLAG_INIT;
        if (!atomic_flag_test_and_set(&warned)) log_api("Không lọc được ảnh, dùng blit (nguồn %d, đích %d, mẫu %u)", fmt, s->cfmt, samples);
    }
    if (!draw) {
        VkImageMemoryBarrier2 a[3] = { turn(src, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, true, false), turn(s->img[at], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true, true), turn(s->mid, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true, true) };
        { const u32 skip = still(layout); if (skip) opt_count(OPT_GPU_BARRIER, 0); barriers(d, f->cmd, a + skip, (s->mid ? 3 : 2) - skip, NULL); }
        VkImageBlit2 z = { .sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2, .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .srcOffsets = { { 0 }, { (i32)w, (i32)h, 1 } }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstOffsets = { { area.x, area.y, 0 }, { area.x + area.w, area.y + area.h, 1 } } };
        VkBlitImageInfo2 b = { .sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2, .srcImage = src, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstImage = s->mid ? s->mid : s->img[at], .dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .regionCount = 1, .pRegions = &z, .filter = w == (u32)area.w && h == (u32)area.h ? VK_FILTER_NEAREST : VK_FILTER_LINEAR };
        if (area.w != area.width || area.h != area.height) {
            VkClearColorValue black = { .float32 = { 0, 0, 0, 1 } };
            VkImageMemoryBarrier2 ready = turn(b.dstImage, b.dstImageLayout, b.dstImageLayout, true, true);
            d->vkCmdClearColorImage(f->cmd, b.dstImage, b.dstImageLayout, &black, 1, &ready.subresourceRange);
            barriers(d, f->cmd, &ready, 1, NULL);
        }
        d->vkCmdBlitImage2(f->cmd, &b);
        if (s->mid) { // chép nguyên bit sang ảnh của surface
            a[0] = turn(s->mid, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, true, false);
            barriers(d, f->cmd, a, 1, NULL);
            VkImageCopy2 y = { .sType = VK_STRUCTURE_TYPE_IMAGE_COPY_2, .srcSubresource = z.srcSubresource, .dstSubresource = z.dstSubresource, .extent = { s->cw, s->ch, 1 } };
            VkCopyImageInfo2 m = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_INFO_2, .srcImage = s->mid, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstImage = s->img[at], .dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .regionCount = 1, .pRegions = &y };
            d->vkCmdCopyImage2(f->cmd, &m);
        }
        a[0] = turn(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout, false, false); a[1] = turn(s->img[at], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, false, true);
        { const u32 skip = still(layout); barriers(d, f->cmd, a + skip, 2 - skip, NULL); }
    }
#ifdef __ANDROID__
    if(s->np) np_overlay(s,f,at,area);
#endif
    VkSemaphore extra_wait = VK_NULL_HANDLE, extra_signal = VK_NULL_HANDLE;
    if (s->fm) {
        u32 slot = s->head % FRAMES;
        // Chỉ dùng mid khi blit vừa chép nguyên bit sang ảnh trình.
        fluid_record(s,f,at,area,interval,t0,w,h,draw ? s->img[at] : s->mid);
        FluidJob *job = &s->fm->jobs[slot];
        if (job->compute) {
            extra_wait = s->fm->stats[slot].got;
            extra_signal = s->done[job->middle];
        }
    }
    if ((r = d->vkEndCommandBuffer(f->cmd)) || (r = submit(d, f->cmd, f->got, s->done[at], f->fence, draw, extra_wait, extra_signal))) {
        if (s->fm) {
            // Submit hỏng chưa tiêu thụ semaphore acquire B.
            chain_drop(s,false);
            d->vkDestroySemaphore(d->h,f->got,NULL);
            f->got = VK_NULL_HANDLE;
        }
        return r;
    }
    if (s->fm) {
        pthread_mutex_lock(&s->m);
        f->busy = true;
        ++s->head;
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->m);
        return 0;
    }
    f->busy = true; s->head++; s->tail = s->head;
    VkPresentInfoKHR p = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &s->done[at], .swapchainCount = 1, .pSwapchains = &s->chain, .pImageIndices = &at };
    MARK("trinh: da nop lenh chep", 0, 0);
    VkPresentTimeGOOGLE when = {0};
    VkPresentTimesInfoGOOGLE times = { VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE, NULL, 1, &when };
    if (opt_on(OPT_SYNC_MAN) && man_read(s)) {
        when.presentID = ++s->man.id;
        if (pacing(interval)) {
            i64 now = (i64)now_ns();
            when.desiredPresentTime = man_target(&s->man, now, frame_next_time(now, (i64)s->man.refresh * interval));
        }
        p.pNext = &times;
        opt_count(OPT_SYNC_MAN, 0);
    } else pace(interval);
    MARK("trinh: het gian nhip", interval, 0); pthread_mutex_lock(&d->queue_mu); r = d->vkQueuePresentKHR(d->queue, &p); pthread_mutex_unlock(&d->queue_mu);
    if (requested && (!r || r == VK_SUBOPTIMAL_KHR)) atomic_fetch_add(&fluid_sent,1);
    if ((!r || r == VK_SUBOPTIMAL_KHR) && gui_native_picture) gui_native_picture(s->window, area);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || (r == VK_SUBOPTIMAL_KHR && chain_moved(s))) s->stale = true;
    if (r == VK_SUBOPTIMAL_KHR) r = 0;
    if (!r && s->told) s->told(s->who); // vkAcquireNextImageKHR đã giữ nhịp
    return r;
}
static VkResult present_copy(Swap *s, VkImage src, VkImageLayout layout, VkFormat fmt, u32 w, u32 h, int interval) {
    if (image_level[IMAGE_FLUID] != 2) s->copy_warned = false;
    else if (!s->copy_warned) {
        fprintf(stderr,"Vigil FluidMotion 2× -> 1×: present_copy chưa hỗ trợ\n");
        s->copy_warned = true;
    }
    Dev *d = s->d; VkResult r; const u32 each = show_bytes(fmt);
    if (!each) { log_api("swap_present: chưa đổi được định dạng %d ra màn hình", fmt); return VK_ERROR_FORMAT_NOT_SUPPORTED; }
    { const u64 t0 = now_ns(); wait_room(s, (u64)depth_of(DEPTH) - 1); { u64 elapsed = now_ns() - t0; timing_wait(elapsed); frame_wait_gpu(elapsed); } }
    if (s->lost) return s->lost;
    Frame *f = &s->f[s->head % FRAMES];
    if ((r = frame_room_usage(d, f, (u64)w * h * each, 0)) || (r = frame_init(d, f))) return r;
    VkImageMemoryBarrier2 a = turn(src, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, true, false);
    if (still(layout)) opt_count(OPT_GPU_BARRIER, 0); else barriers(d, f->cmd, &a, 1, NULL);
    VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { w, h, 1 } };
    VkCopyImageToBufferInfo2 c = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = src, .srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .dstBuffer = f->buf, .regionCount = 1, .pRegions = &z };
    d->vkCmdCopyImageToBuffer2(f->cmd, &c);
    a = turn(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout, false, false);
    VkMemoryBarrier2 g = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, .srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, .dstAccessMask = VK_ACCESS_2_HOST_READ_BIT };
    barriers(d, f->cmd, &a, !still(layout), &g);
    if ((r = d->vkEndCommandBuffer(f->cmd)) || (r = submit(d, f->cmd, VK_NULL_HANDLE, VK_NULL_HANDLE, f->fence, false, VK_NULL_HANDLE, VK_NULL_HANDLE))) return r;
    f->fmt = fmt; f->w = w; f->h = h; f->interval = interval;
    pthread_mutex_lock(&s->m);
    f->busy = true; s->head++;
    if (!s->threaded) { s->threaded = true; if (!self || !thread_start_host(show_loop, s)) s->threaded = false; }
    pthread_cond_broadcast(&s->cv);
    pthread_mutex_unlock(&s->m);
    static int steady = -1;
    if (steady < 0) steady = getenv("VIGIL_SHOT") != NULL; // đang chụp theo số khung: đi từng khung một, để lần chạy nào cũng cùng số
    if (!s->threaded || steady) wait_room(s, 0);
    return 0;
}
Swap *swap_new(Dev *d, u64 hwnd) {
    Swap *s = d ? calloc(1, sizeof(*s)) : NULL;
    if (!s) return NULL;
    s->d = d; s->hwnd = hwnd;
    const char *frame = getenv("VIGIL_FRAME");
    s->frame_mode = frame && !strcmp(frame, "1") ? FRAME_STRETCH :
                    frame && !strcmp(frame, "2") ? FRAME_16_9 : FRAME_FIT;
    const char *base = getenv("VIGIL_OPTICS_BASE"), *size = getenv("VIGIL_SCREEN");
    if (base && size && sscanf(base, "%ux%u", &s->output_w, &s->output_h) == 2 &&
        s->output_w <= 8192 && s->output_h <= 8192)
        sscanf(size, "%ux%u", &s->virtual_w, &s->virtual_h);
    pthread_mutex_init(&s->m, NULL); pthread_cond_init(&s->cv, NULL);
    u64 fp = fp_enter(); window_open(s); fp_leave(fp);
    return s;
}
void swap_notify(Swap *s, void (*fn)(void *), void *who) { s->who = who; s->told = fn; }
void swap_scrgb(Swap *s, bool enabled) { atomic_store_explicit(&s->scrgb, enabled, memory_order_relaxed); }
void swap_free(Swap *s) {
    if (!s) return;
    Dev *d = s->d; u64 fp = fp_enter();
    pthread_mutex_lock(&s->m);
    s->quit = true; pthread_cond_broadcast(&s->cv);
    while (s->threaded) pthread_cond_wait(&s->cv, &s->m);
    pthread_mutex_unlock(&s->m);
    chain_drop(s, true); if (s->native && gui_native_release) gui_native_release();
    fluid_program_drop(s);
    cache_tick(d, true);
    for (int i = 0; i < FRAMES; i++) {
        Frame *f = &s->f[i];
        if (f->busy) d->vkWaitForFences(d->h, 1, &f->fence, 1, ~0ull);
        if (f->got) d->vkDestroySemaphore(d->h, f->got, NULL);
        if (f->fence) d->vkDestroyFence(d->h, f->fence, NULL);
        if (f->pool) d->vkDestroyCommandPool(d->h, f->pool, NULL);
        if (f->buf) d->vkDestroyBuffer(d->h, f->buf, NULL);
        gpu_free(d, &f->mem);
    }
    pthread_mutex_destroy(&s->m); pthread_cond_destroy(&s->cv);
    free(s->px); free(s);
    fp_leave(fp);
}
u32 swap_present(Swap *s, VkImage src, VkImageLayout layout, VkFormat fmt, u32 w, u32 h, int interval) {
    return swap_present_image(s, src, layout, fmt, w, h, interval, false, 1);
}
u32 swap_present_image(Swap *s, VkImage src, VkImageLayout layout, VkFormat fmt, u32 w, u32 h, int interval, bool sampled, u32 samples) {
    int ww = 0, wh = 0;
    if (!s || !src || !w || !h) return DXGI_ERROR_INVALID_CALL;
    // Cả blit lẫn sampler2D đều cần ảnh đã resolve.
    if (samples > 1) { log_api("Cần resolve trước khi trình (%u mẫu)", samples); return DXGI_ERROR_INVALID_CALL; }
    dvk_memory_tick(s->d);
    if (!gui_client_size(s->hwnd, &ww, &wh) || ww <= 0 || wh <= 0) return DXGI_STATUS_OCCLUDED;
    u64 fp = fp_enter();
    if (s->native) { // Android thu lại cửa sổ khi ứng dụng xuống nền, rồi đưa cửa sổ khác lúc quay lên
        void *w = gui_native_window ? gui_native_window(s->hwnd) : NULL;
        if (w != s->window) chain_drop(s, true);
        if (gui_native_window && !w) { fp_leave(fp); return DXGI_STATUS_OCCLUDED; }
        if (!s->surface && !window_open(s)) { fp_leave(fp); return DXGI_STATUS_OCCLUDED; }
    }
    cache_tick(s->d, false);
    if (fl_on() || gpu_dem || atomic_load_explicit(&ram_stats, memory_order_relaxed) || opt_on(OPT_MEM_PREPARE)) time_close(s->d);
    frame_present();
    VkResult r = s->surface ? present_driver(s, src, layout, fmt, w, h, interval, (u32)ww, (u32)wh, sampled, samples) : present_copy(s, src, layout, fmt, w, h, interval);
    // A withdrawn surface can fail at creation, acquisition or presentation.
    // Preserve the device and let a newly attached surface rebuild the chain.
    if (s->native && r == VK_ERROR_SURFACE_LOST_KHR) {
        chain_drop(s, true);
        fp_leave(fp);
        return DXGI_STATUS_OCCLUDED;
    }
    if (s->native && r == VK_ERROR_OUT_OF_DATE_KHR) {
        s->stale = true;
        fp_leave(fp);
        return DXGI_STATUS_OCCLUDED;
    }
    fp_leave(fp);
    if (r) { vet_check(r, "present"); log_api("swap_present: %d", r); }
    return r == 0 ? D3D_OK : r == VK_ERROR_DEVICE_LOST ? DXGI_ERROR_DEVICE_REMOVED : r == VK_ERROR_OUT_OF_HOST_MEMORY || r == VK_ERROR_OUT_OF_DEVICE_MEMORY ? E_OUTOFMEMORY : DXGI_ERROR_INVALID_CALL;
}
void swap_wait_latency(Swap *s, int frames) {
    if (!s) return;
    if (frames > 0) frames = depth_of(frames);
    u64 fp = fp_enter();
    if (s->fm) wait_room(s,frames > 0 ? (u64)frames : 0);
    if (!s->surface) wait_room(s, frames > 0 ? (u64)frames : 0);
    else for (int i = frames > 0 ? frames : 0; i < FRAMES && (u64)i < s->head; i++) { // khung cũ hơn `frames` lượt phải xong
        Frame *f = &s->f[(s->head - 1 - (u64)i) % FRAMES];
        if (frame_retire(s->d, f)) break;
    }
    fp_leave(fp);
}
