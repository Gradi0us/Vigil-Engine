// Lớp Direct3D viết riêng của engine: chỗ nối giữa các tệp d3d_*.c và nt_d3d*.c, nt_dxgi.c, nt_d3dc.c.
// Tất cả là mã C chạy thẳng trên ARM64, gọi thẳng driver Vulkan của máy. Không qua DXVK hay VKD3D.
//
//   d3d_vk.c    thiết bị Vulkan dùng chung, bộ cấp bộ nhớ GPU, bảng định dạng, đưa ảnh ra cửa sổ
//   d3d_gfx.c   máy vẽ kiểu "đặt trạng thái rồi vẽ" cho Direct3D 9, 10, 11: buffer, ảnh, view, pipeline, lệnh, đồng bộ
//   d3d_sm5.c   shader DXBC mức 4.0 tới 5.1 -> SPIR-V      d3d_sm3.c   shader mức 1 tới 3 và phần cố định của D3D9 -> SPIR-V
//   d3d_dxil.c  shader DXIL mức 6.x -> SPIR-V              nt_d3dc.c   d3dcompiler_47: HLSL -> DXBC, reflection
//   nt_dxgi.c   dxgi.dll     nt_d3d11.c  d3d11, d3d10, d3d10_1, d3d10core     nt_d3d9.c  d3d9.dll     nt_d3d12.c  d3d12.dll (đi thẳng Vulkan, không qua d3d_gfx)
#pragma once
#include "nt_ext.h"
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

extern const Api api_dxgi[], api_d3d11[], api_d3d9[], api_d3d12[], api_d3dc[];

// Mã HRESULT hay dùng
enum { D3D_OK = 0, D3D_FALSE = 1 };
#define E_NOTIMPL      0x80004001u
#define E_NOINTERFACE  0x80004002u
#define E_POINTER      0x80004003u
#define E_FAIL         0x80004005u
#define E_OUTOFMEMORY  0x8007000Eu
#define E_INVALIDARG   0x80070057u
#define DXGI_ERROR_INVALID_CALL     0x887A0001u
#define DXGI_ERROR_NOT_FOUND        0x887A0002u
#define DXGI_ERROR_MORE_DATA        0x887A0003u
#define DXGI_ERROR_UNSUPPORTED      0x887A0004u
#define DXGI_ERROR_DEVICE_REMOVED   0x887A0005u
#define DXGI_ERROR_WAS_STILL_DRAWING 0x887A000Au

// ======== d3d_vk.c: thiết bị Vulkan ========
#define DVK_INSTANCE(X) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceMemoryProperties2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceFormatProperties2) X(vkGetPhysicalDeviceImageFormatProperties2) X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr)
#define DVK_DEVICE(X) X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkQueueSubmit2) X(vkQueueWaitIdle) X(vkDeviceWaitIdle) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkFlushMappedMemoryRanges) X(vkInvalidateMappedMemoryRanges) \
    X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements2) X(vkBindBufferMemory2) X(vkCreateBufferView) X(vkDestroyBufferView) X(vkGetBufferDeviceAddress) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements2) X(vkBindImageMemory2) X(vkGetImageSubresourceLayout) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateSampler) X(vkDestroySampler) \
    X(vkCreateFence) X(vkDestroyFence) X(vkResetFences) X(vkWaitForFences) X(vkGetFenceStatus) X(vkCreateSemaphore) X(vkDestroySemaphore) X(vkGetSemaphoreCounterValue) X(vkWaitSemaphores) X(vkSignalSemaphore) \
    X(vkCreateEvent) X(vkDestroyEvent) X(vkSetEvent) X(vkResetEvent) X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkGetQueryPoolResults) X(vkResetQueryPool) \
    X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool) X(vkAllocateCommandBuffers) X(vkFreeCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) \
    X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkGetPipelineCacheData) X(vkCreateGraphicsPipelines) X(vkCreateComputePipelines) X(vkDestroyPipeline) \
    X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateDescriptorUpdateTemplate) X(vkDestroyDescriptorUpdateTemplate) X(vkUpdateDescriptorSetWithTemplate) \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) X(vkCmdSetViewportWithCount) X(vkCmdSetScissorWithCount) X(vkCmdSetBlendConstants) X(vkCmdSetStencilReference) X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) \
    X(vkCmdSetDepthBias) X(vkCmdSetDepthBounds) X(vkCmdSetLineWidth) X(vkCmdSetCullMode) X(vkCmdSetFrontFace) X(vkCmdSetPrimitiveTopology) X(vkCmdSetPrimitiveRestartEnable) X(vkCmdSetDepthTestEnable) X(vkCmdSetDepthWriteEnable) \
    X(vkCmdSetDepthCompareOp) X(vkCmdSetStencilTestEnable) X(vkCmdSetStencilOp) X(vkCmdSetDepthBiasEnable) X(vkCmdSetRasterizerDiscardEnable) X(vkCmdBindVertexBuffers2) X(vkCmdBindIndexBuffer) \
    X(vkCmdDraw) X(vkCmdDrawIndexed) X(vkCmdDrawIndirect) X(vkCmdDrawIndexedIndirect) X(vkCmdDrawIndirectCount) X(vkCmdDrawIndexedIndirectCount) X(vkCmdDispatch) X(vkCmdDispatchIndirect) \
    X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdClearAttachments) X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) X(vkCmdResolveImage2) X(vkCmdBlitImage2) X(vkCmdCopyBuffer2) X(vkCmdCopyImage2) \
    X(vkCmdCopyBufferToImage2) X(vkCmdCopyImageToBuffer2) X(vkCmdFillBuffer) X(vkCmdUpdateBuffer) X(vkCmdPipelineBarrier2) X(vkCmdBeginQuery) X(vkCmdEndQuery) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp2) \
    X(vkCmdCopyQueryPoolResults) X(vkCmdExecuteCommands) X(vkCmdSetEvent2) X(vkCmdResetEvent2) X(vkCmdWaitEvents2)
// Có thể vắng (NULL) nếu driver không khai phần mở rộng
#define DVK_OPTIONAL(X) X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) X(vkCmdBeginTransformFeedbackEXT) X(vkCmdEndTransformFeedbackEXT) \
    X(vkCmdBindTransformFeedbackBuffersEXT) X(vkCmdDrawIndirectByteCountEXT) X(vkCmdBeginQueryIndexedEXT) X(vkCmdEndQueryIndexedEXT) X(vkCmdBeginConditionalRenderingEXT) X(vkCmdEndConditionalRenderingEXT) X(vkCmdSetPatchControlPointsEXT) X(vkSetDebugUtilsObjectNameEXT)
// Tương thích cả bộ header trước maintenance5.
#ifdef VK_KHR_maintenance5
typedef VkRenderingAreaInfoKHR AreaInfo;
#else
typedef struct { VkStructureType sType; const void *pNext; u32 viewMask, count; const VkFormat *formats; VkFormat depth, stencil; } AreaInfo;
#endif
typedef struct Dev {
    void (VKAPI_PTR *area_grid)(VkDevice, const AreaInfo *, VkExtent2D *); u32 area_test;
    VkInstance inst; VkPhysicalDevice phys; VkDevice h; VkQueue queue; u32 family; // một hàng đợi đồ hoạ dùng chung
    pthread_mutex_t queue_mu;                       // giữ khi gọi vkQueue*
    VkPhysicalDeviceProperties props; VkPhysicalDeviceVulkan12Properties props12; VkPhysicalDeviceMemoryProperties mem;
    VkPhysicalDeviceFeatures f; VkPhysicalDeviceVulkan11Features f11; VkPhysicalDeviceVulkan12Features f12; VkPhysicalDeviceVulkan13Features f13; // tính năng đã BẬT, không phải chỉ có
    bool xfb, depth_clip, custom_border, vertex_divisor, robust2, null_descriptor, mutable_desc, conditional, fill_modes, ext_dyn3, mem_budget, bc; // phần mở rộng đã bật; bc: có nén BC
    u32 api; int gpu_memory_mb; VkPipelineCache cache; char name[256];
#define X(n) PFN_##n n;
    DVK_INSTANCE(X) DVK_DEVICE(X) DVK_OPTIONAL(X)
#undef X
} Dev;
void gpu_mark(Dev *d, VkCommandBuffer cb, u32 api, u64 draw, u64 shader);
Dev *dev_get(void);                                 // tạo ở lần gọi đầu, dùng chung cả tiến trình; NULL nếu máy không có Vulkan 1.3 (hoặc 1.2 kèm đủ phần mở rộng)
void clip_install(Dev *d);                          // d3d_clip.c: bù clip và cull distance khi GPU không có
bool dev_ext(const Dev *d, const char *name);       // phần mở rộng đã bật

typedef struct { VkDeviceMemory mem; u64 off, size; void *map; void *block; u32 type; bool coherent; } GpuMem; // map: NULL nếu CPU không thấy
enum { MEM_GPU = 0, MEM_UPLOAD = 1, MEM_READBACK = 2, MEM_LIVE = 3 }; // MEM_LIVE: như READBACK nhưng chương trình Map một lần rồi đọc mãi (D3D12), nên phải HOST_COHERENT kể cả khi mất bộ đệm (Mali không có loại đủ cả hai).
// MEM_UPLOAD: CPU ghi, GPU đọc; ưu tiên vừa DEVICE_LOCAL vừa HOST_VISIBLE. MEM_READBACK: phải HOST_CACHED
VkResult gpu_submit(Dev *d, VkQueue q, const VkSubmitInfo2 *i, VkFence fence); // như vkQueueSubmit2 một lô, chia nhỏ khi quá nhiều command buffer. Người gọi giữ khoá của hàng đợi; mọi semaphore chờ phải là timeline
bool gpu_alloc(Dev *d, const VkMemoryRequirements *q, int kind, bool linear, bool dedicated, VkImage image, VkBuffer buffer, GpuMem *out); // cắt từ khối lớn; an toàn nhiều luồng
void gpu_label(const GpuMem *m, int label);
void gpu_free(Dev *d, GpuMem *m);

typedef struct { // một dòng cho mỗi DXGI_FORMAT
    VkFormat vk, srgb, depth, uint;                 // định dạng thường, dạng sRGB (0 nếu không), dạng khi dùng làm depth-stencil (0 nếu không), dạng nguyên cùng cỡ cho UAV R32_UINT
    u8 bytes, bw, bh;                               // byte mỗi khối, cỡ khối (1 hay 4)
    u8 typeless;                                    // số DXGI_FORMAT typeless của họ, 0 nếu không có
    u8 comps, kind;                                 // số thành phần; kind: 0 float/unorm/snorm, 1 sint, 2 uint
    u8 swizzle[4];                                  // VkComponentSwizzle để giống Windows (ví dụ A8, B8G8R8X8)
    const char *name;
} DxFmt;
const DxFmt *dx_format(u32 dxgi);                   // NULL nếu lạ
u32 dx_format_of(VkFormat f);
VkFormat d3d9_format(u32 d3dfmt, u32 *dxgi);        // D3DFORMAT -> Vulkan, và DXGI tương ứng nếu có. 0 nếu không hỗ trợ
u64 dx_row_pitch(const DxFmt *f, u32 w); u64 dx_slice_size(const DxFmt *f, u32 w, u32 h);

// Đưa ảnh ra cửa sổ. Back buffer là ảnh Vulkan thường; mỗi lần Present gọi swap_present một lần.
typedef struct Swap Swap;
Swap *scene_filter_new(Dev *d, VkImage src, VkImage dst, VkFormat fmt, u32 w, u32 h, int mode);
void scene_filter_free(Swap *s);
void scene_filter_draw(Swap *s, VkCommandBuffer cmd, VkImage src, int mode);
void swap_filtered(Swap *s, bool filtered);
Swap *swap_new(Dev *d, u64 hwnd);                   // chọn đường: cửa sổ thật của máy (vkCreateSwapchainKHR) hay chép về rồi gui_present_image
void swap_free(Swap *s);
void swap_scrgb(Swap *s, bool enabled);
// Gọi khi mọi lệnh vẽ vào src đã nộp. src đang ở `layout`, được trả về đúng layout đó. interval 0: không chờ nhịp. Trả HRESULT (0, DXGI_STATUS_OCCLUDED...).
u32 swap_present(Swap *s, VkImage src, VkImageLayout layout, VkFormat fmt, u32 w, u32 h, int interval);
u32 swap_present_image(Swap *s, VkImage src, VkImageLayout layout, VkFormat fmt, u32 w, u32 h, int interval, bool sampled, u32 samples);
void d3d9_swizzle(u32 d3dfmt, u8 out[4]);           // VkComponentSwizzle cho L8, A8L8, ATI2...
u64 dvk_memory_used(void);                          // byte GPU đã cấp
void swap_wait_latency(Swap *s, int frames);        // chờ tới khi không quá `frames` khung đang bay

// ======== shader -> SPIR-V ========
enum { SH_VS, SH_HS, SH_DS, SH_GS, SH_PS, SH_CS, SH_AS, SH_MS, SH_STAGES };
enum { RES_CBV, RES_SRV, RES_UAV, RES_SAMPLER, RES_VS_BUFFER };
enum { DIM_NONE, DIM_TBUF, DIM_RAW, DIM_STRUCT, DIM_1D, DIM_1DA, DIM_2D, DIM_2DA, DIM_2DMS, DIM_2DMSA, DIM_3D, DIM_CUBE, DIM_CUBEA };
typedef struct {
    u8 cls, dim, comp;                              // comp: 0 float, 1 int, 2 uint (texture và typed buffer)
    u8 counter, compare, written, read;             // UAV có bộ đếm ẩn; sampler so sánh; UAV có ghi, có đọc
    u32 space, reg, count;                          // thanh ghi HLSL. count = 0: mảng không giới hạn
    u32 size;                                       // CBV: số vec4 khai báo. DIM_STRUCT: cỡ phần tử (byte)
} ShRes;
// Cách shader nhìn từng loại ở phía Vulkan (cả bốn bộ dịch phải theo):
//   CBV: uniform buffer { vec4 a[] }, hoặc storage buffer nếu size > 4096.  SRV/UAV typed buffer: uniform/storage texel buffer.  RAW, STRUCT: storage buffer { uint a[] } (SRV thì NonWritable).
//   Texture: sampled image và sampler TÁCH rời.  UAV texture: storage image.  Bộ đếm: storage buffer { uint n } ở chỗ khác, locate gọi thêm lần nữa với cls = RES_UAV, dim = DIM_NONE, counter = 1.
enum { LOC_SET, LOC_PUSH, LOC_ADDR };               // LOC_SET: descriptor. LOC_PUSH: dữ liệu CBV nằm ngay trong push constant. LOC_ADDR: địa chỉ GPU 64 bit nằm trong push constant (root CBV/SRV/UAV)
// LOC_SET với bit 31 của offset: chỉ số = index + u32 trong push constant tại byte (offset & 0x7fffffff) + chỉ số trong shader (bảng descriptor của D3D12). space = ~0: ResourceDescriptorHeap, SamplerDescriptorHeap.
typedef struct { u8 how; u32 set, binding, index; u32 offset; bool array; } ShLoc; // index: phần tử đầu trong mảng descriptor; array: binding là mảng, chỉ số động được. offset: vị trí byte trong push constant
typedef struct {
    void *who;
    bool (*locate)(void *who, int stage, const ShRes *r, ShLoc *out); // chỗ đặt mỗi tài nguyên, do nơi gọi quyết định. false: shader hỏng
    u32 push_size;                                  // tổng số byte khối push constant (0 nếu không dùng)
    bool demote, sample_shading, point_size;        // demote: discard kiểu D3D (helper chạy tiếp). point_size: VS/DS/GS phải ghi PointSize = 1
    bool float_controls;                            // driver nhận SignedZeroInfNanPreserve 32 bit
    bool xfb; const void *so_decl; u32 so_count; u32 so_stride[4]; int so_raster; // stream output: D3D11_SO_DECLARATION_ENTRY[]
    u32 spec[8];                                    // riêng cho từng bộ dịch. DXBC: [0] = 1 là dual source (SV_Target1 thành Index 1), [1] = 1 là driver thiếu StorageImageReadWithoutFormat, [2] = 1 là buffer thô/cấu trúc có độ lệch byte (hỏi locate với counter 2, 3), [3] = số mẫu của đích vẽ, [4] = hàng vào PS theo từng primitive. D3D9: xem d3d_sm3.h
    const u32 *class_tables; u32 class_count;
    bool so_compute, vs_uav_compute;
    bool gs_split; // Raster with independent GS atomic reduced by the runtime.
} ShOpts;
enum { SO_WORDS = 132 }; // bốn từ điều khiển và 32 thanh ghi vec4
typedef struct { u32 stream; const char *name; u32 index; u8 start, count, slot; } SoField;
// Four draw words + four words/register fit seven inputs in the portable
// 128-byte push range. Wider signatures use an immutable raw SRV instead.
enum { VS_FETCH_INLINE=7, VS_FETCH_MAX=32 };
// Private descriptors of a vertex shader lowered to compute. Indices here
// are independent of the application's t0..127 and u0..63 registers.
enum { VS_BUF_OUT, VS_BUF_ARGS, VS_BUF_IB, VS_BUF_META, VS_BUF_FETCH,
       VS_BUF_COUNT = VS_BUF_FETCH + VS_FETCH_MAX };
typedef struct { char name[32]; u8 index, reg, mask, used, sysval, type, stream; } ShElem; // type: 1 uint, 2 int, 3 float. sysval: số D3D_NAME (1 POSITION, 2 CLIP, 3 CULL, 4 RT_INDEX, 5 VP_INDEX, 6 VERTEXID, 8 INSTANCEID, 64 TARGET, 65 DEPTH, 66 COVERAGE...)
typedef struct {
    u32 *code; size_t words;                        // SPIR-V 1.6 (Vulkan 1.3). malloc, dùng shader_free
    int stage; ShRes *res; int res_n;
    ShElem in[32], out[64], patch[32]; int in_n, out_n, patch_n;
    u32 local[3];                                   // CS: numthreads
    u32 cp_in, cp_out, domain, partition, out_prim; // HS, DS
    u32 gs_sum_kind, gs_sum_word, gs_sum_value, gs_sum_slot, ticket_word, ticket_bias, ticket_step;
    u16 tess_triangles, tess_vertices; // Per integer patch; 0 unknown, 0xffff mapped factors.
    u16 tess_factor_map; // Two bits per outer/inner lane. Bit 12 denotes quad.
    u32 gs_in, gs_out, gs_max;                      // GS
    bool early_z, writes_depth, writes_coverage, sample_rate, vs_uav_compute;
    u8 tess_lanes; // bit mask of the outer factors in one float4
    u8 tess_activity; // 0 unknown, 1 statically culled, 2 statically active, 3+slot for cb[PrimitiveID].x
    u8 fetch_n, fetch_reg[VS_FETCH_MAX], fetch_type[VS_FETCH_MAX];
    u8 replay_regs; // Physical float4 records, independent of packed signature length.
    char err[256];
} Shader;
// spec[6] của SM5 là mặt nạ thanh ghi nội suy tuyến tính được xử lý ở cả VS và PS.
u32 dxbc_linear_mask(const void *blob, size_t size);
bool dxbc_linear_pair(const void *vs, size_t nv, const void *ps, size_t np, u32 mask);
bool shader_dxbc(const void *blob, size_t size, const ShOpts *o, Shader *out);  // d3d_sm5.c. Thấy đoạn DXIL thì tự gọi shader_dxil
bool shader_dxil(const void *blob, size_t size, const ShOpts *o, Shader *out);  // d3d_dxil.c; blob là cả hộp DXBC
bool shader_sm3(const u32 *tokens, size_t max, const ShOpts *o, Shader *out);   // d3d_sm3.c
void shader_free(Shader *s);                                                    // d3d_sm5.c
const u8 *dxbc_chunk(const void *blob, size_t size, const char *tag, u32 *len); // d3d_sm5.c: tìm một đoạn (ISGN, SHEX, RTS0...) trong hộp DXBC, kiểm biên
int dxbc_signature(const u8 *chunk, u32 len, const char *tag, ShElem *out, int max); // d3d_sm5.c: đọc ISGN, ISG1, OSGN, OSG1, OSG5, PCSG, PSG1. Trả số phần tử, -1 nếu hỏng
u32 hlsl_compile(const char *src, size_t len, const char *file, const char *entry, const char *target, u32 flags, void **blob, size_t *size, char **messages); // nt_d3dc.c, cho thử nghiệm trong máy

// ======== d3d_gfx.c: máy vẽ cho D3D9, 10, 11 ========
// GCtx nhận trạng thái và lệnh từ MỘT luồng tại một thời điểm (nơi gọi tự khóa). Tự lo: đổi layout, rào chắn, đổi tên buffer khi ghi đè, gộp pass, pipeline cache, descriptor, vòng khung.
typedef struct GBuf GBuf; typedef struct GTex GTex; typedef struct GView GView; typedef struct GSamp GSamp; typedef struct GShader GShader; typedef struct GCtx GCtx; typedef struct GQuery GQuery;
enum { G_VERTEX = 1, G_INDEX = 2, G_CONST = 4, G_SRV = 8, G_UAV = 16, G_RT = 32, G_DEPTH = 64, G_INDIRECT = 128, G_SO = 256, G_CUBE = 512, G_MUTABLE = 1024 };
enum { G_DEFAULT, G_DYNAMIC, G_STAGING, G_IMMUTABLE };          // DYNAMIC: CPU ghi thường xuyên, map-discard đổi vùng nhớ mới. STAGING: CPU đọc/ghi
GBuf *gbuf_new(Dev *d, u64 size, u32 use, int usage, const void *init); void gbuf_free(GBuf *b); u64 gbuf_size(const GBuf *b);
typedef struct { u32 w, h, depth, layers, mips, samples; int type; /* 1, 2, 3 chiều */ VkFormat fmt; u32 use; int usage; } GTexDesc;
typedef struct { const void *p; u32 row, slice; } GInit;
GTex *gtex_new(Dev *d, const GTexDesc *t, const GInit *init /* layers x mips, hoặc NULL */); void gtex_free(GTex *t); void gtex_hold(GTex *t); /* thêm một chủ */ const GTexDesc *gtex_desc(const GTex *t);
VkImage gtex_image(GTex *t);
// Một view cho mọi việc: SRV, UAV, RTV, DSV. viewType, fmt, dải mip và lớp. aspect 0: tự suy.
typedef struct { GTex *tex; VkImageViewType type; VkFormat fmt; VkComponentMapping map; u32 mip, mips, layer, layers; VkImageAspectFlags aspect; bool read_depth, read_stencil; // DSV chỉ đọc
                 GBuf *buf; u64 off, size; u32 stride; GBuf *counter; u64 counter_off; float min_lod; } GViewDesc; // buf: khi view nhìn buffer; fmt != 0 là typed
GView *gview_new(Dev *d, const GViewDesc *v, u32 use); void gview_free(GView *v);
GSamp *gsamp_new(Dev *d, const VkSamplerCreateInfo *i, const float border[4]); void gsamp_free(GSamp *s);
// Shader của máy vẽ: đã dịch bằng gfx_opts() dưới đây, nên chỗ đặt tài nguyên theo quy ước chung: set 0, binding = gfx_slot(...)
void gfx_opts(Dev *d, ShOpts *o);                   // điền locate và các cờ hợp với d
bool gfx_so_compute(Dev *d);
bool gshader_is_so(const GShader *s);
GShader *gshader_so(Dev *d, Shader *s, const ShOpts *o);
typedef bool (*GSpecialize)(Dev *, const void *, Shader *);
GShader *gshader_variant(GShader *base, GSpecialize build, const void *data, size_t size);
GShader *gshader_new(Dev *d, const Shader *s); void gshader_free(GShader *s);
GShader *gshader_split_gs(Dev *, const Shader *);

typedef struct { u32 loc, slot, off; VkFormat fmt; bool instance; u32 step; } GAttr;
typedef struct { bool on, a2c, logic; VkLogicOp op; u32 sample_mask; bool independent; struct { bool on; u8 src, dst, op, srca, dsta, opa, mask; } rt[8]; } GBlend; // các số là VkBlendFactor, VkBlendOp; mask: VkColorComponentFlags
typedef struct { bool test, write, stencil; u8 cmp; u8 rmask, wmask; struct { u8 fail, zfail, pass, cmp; } front, back; } GDepth;
typedef struct { u8 cull, front_ccw, wire, depth_clip, scissor, msaa, line_aa, forced_samples; i32 bias; float bias_clamp, bias_slope; } GRaster;   // cull: VkCullModeFlags

GCtx *gfx_new(Dev *d); void gfx_free(GCtx *g);
void gfx_shader(GCtx *g, int stage, GShader *s);    // NULL: bỏ tầng đó
void gfx_cbuf(GCtx *g, int stage, u32 slot, GBuf *b, u64 off, u64 size);
void gfx_srv(GCtx *g, int stage, u32 slot, GView *v); void gfx_uav(GCtx *g, int stage, u32 slot, GView *v); void gfx_sampler(GCtx *g, int stage, u32 slot, GSamp *s);
void gfx_input(GCtx *g, const GAttr *a, int n); void gfx_vbuf(GCtx *g, u32 slot, GBuf *b, u64 off, u32 stride); void gfx_ibuf(GCtx *g, GBuf *b, u64 off, VkIndexType t);
void gfx_topology(GCtx *g, VkPrimitiveTopology t, u32 patch, bool restart);
void gfx_targets(GCtx *g, GView *const *rt, int n, GView *ds);
void gfx_viewports(GCtx *g, const VkViewport *v, int n); void gfx_scissors(GCtx *g, const VkRect2D *r, int n); // viewport theo kiểu D3D (y xuống); máy vẽ tự lật
void gfx_blend(GCtx *g, const GBlend *b); void gfx_blend_color(GCtx *g, const float c[4]); void gfx_depth(GCtx *g, const GDepth *d); void gfx_stencil_ref(GCtx *g, u32 ref); void gfx_raster(GCtx *g, const GRaster *r);
void gfx_so(GCtx *g, GBuf *const *b, const u64 *off, int n); // off = ~0: nối tiếp chỗ cũ
void gfx_draw(GCtx *g, u32 n, u32 inst, u32 first, u32 first_inst); void gfx_draw_indexed(GCtx *g, u32 n, u32 inst, u32 first, i32 base, u32 first_inst);
void gfx_draw_indirect(GCtx *g, GBuf *b, u64 off, bool indexed); void gfx_draw_auto(GCtx *g);
void gfx_dispatch(GCtx *g, u32 x, u32 y, u32 z); void gfx_dispatch_indirect(GCtx *g, GBuf *b, u64 off);
void gfx_clear_color(GCtx *g, GView *v, const VkClearColorValue *c, const VkRect2D *r, int n); void gfx_clear_depth(GCtx *g, GView *v, VkImageAspectFlags a, float z, u32 s, const VkRect2D *r, int n);
void gfx_clear_uav(GCtx *g, GView *v, const VkClearColorValue *c, bool is_float);
void gfx_copy_buf(GCtx *g, GBuf *d, u64 doff, GBuf *s, u64 soff, u64 n);
void gfx_copy_tex(GCtx *g, GTex *d, u32 dmip, u32 dlayer, VkOffset3D dat, GTex *s, u32 smip, u32 slayer, VkOffset3D sat, VkExtent3D size);
void gfx_resolve(GCtx *g, GTex *d, u32 dmip, u32 dlayer, GTex *s, u32 smip, u32 slayer, VkFormat fmt);
void gfx_blit(GCtx *g, GView *d, const VkRect2D *dr, GView *s, const VkRect2D *sr, bool linear); // StretchRect của D3D9
void gfx_mips(GCtx *g, GView *v);                   // GenerateMips
void gfx_update_buf(GCtx *g, GBuf *d, u64 off, u64 n, const void *p); void gfx_update_tex(GCtx *g, GTex *d, u32 mip, u32 layer, const VkOffset3D *at, const VkExtent3D *size, const void *p, u32 row, u32 slice);
// Map: buffer trả con trỏ thẳng. mode: 0 đọc, 1 ghi, 2 đọc và ghi, 3 discard, 4 không ghi đè. nowait: trả false nếu GPU còn dùng.
bool gfx_map_buf(GCtx *g, GBuf *b, int mode, bool nowait, void **p); void gfx_unmap_buf(GCtx *g, GBuf *b);
bool gfx_map_tex(GCtx *g, GTex *t, u32 mip, u32 layer, int mode, bool nowait, void **p, u32 *row, u32 *slice); void gfx_unmap_tex(GCtx *g, GTex *t, u32 mip, u32 layer);
void gfx_copy_counter(GCtx *g, GBuf *d, u64 off, GView *uav); void gfx_set_counter(GCtx *g, GView *uav, u32 v);
enum { Q_EVENT, Q_OCCLUSION, Q_OCCLUSION_BOOL, Q_TIMESTAMP, Q_PIPELINE, Q_SO }; // Q_TIMESTAMP trả nano giây
GQuery *gquery_new(Dev *d, int kind); void gquery_free(GQuery *q); void gfx_query_begin(GCtx *g, GQuery *q); void gfx_query_end(GCtx *g, GQuery *q);
bool gfx_query_get(GCtx *g, GQuery *q, bool flush, u64 out[16]); // Q_PIPELINE: 11 số theo thứ tự D3D11. Q_SO: ghi được, cần. false: chưa xong
void gfx_flush(GCtx *g); void gfx_finish(GCtx *g);  // nộp lệnh; nộp và chờ xong
u32 gfx_present(GCtx *g, Swap *s, GTex *back, int interval);
bool gfx_scene11(GCtx *g, unsigned draws, GView *out, GView *source,
                 GShader *vs, GShader *ps, u32 w, u32 h, int mode);
// Vòng đời: *_free chỉ thả lượt giữ của nơi gọi; đối tượng thật còn sống tới khi GPU dùng xong và ngữ cảnh không còn gắn nó.

// Ngữ cảnh ghi sau (deferred context): cùng bộ hàm, ghi vào danh sách rồi phát lại
GCtx *gfx_deferred(Dev *d); typedef struct GList GList; GList *gfx_record_end(GCtx *deferred); void gfx_play(GCtx *g, GList *l); void glist_free(GList *l);

// ======== nt_dxgi.c, nt_d3d11.c, nt_d3d12.c nói chuyện với nhau ========
// DXGI tạo swapchain cho thiết bị nào thì hỏi thiết bị đó cấp back buffer. device: con trỏ COM mà chương trình đưa vào CreateSwapChain (ID3D11Device, ID3D10Device hoặc ID3D12CommandQueue).
typedef struct {
    void *(*backbuffer)(void *device, u32 w, u32 h, u32 dxgi_fmt, u32 usage, u32 index, u32 flags); // trả đối tượng COM (ID3D11Texture2D / ID3D12Resource), một lượt giữ
    u32 (*present)(void *device, void *backbuffer, Swap *s, int interval, u32 flags);
    void (*rotate)(void *device, void *const *backbuffers, int n);       // D3D11: sau Present, buffer 0 phải là ảnh kế tiếp. NULL nếu không cần
} DxPresent;
const DxPresent *d3d11_presenter(void *unknown);   // nt_d3d11.c: NULL nếu không phải thiết bị của mình
const DxPresent *d3d12_presenter(void *unknown);   // nt_d3d12.c
u32 dxgi_wrap_device(void *d3d_device, const Guid *iid, void **out); // nt_dxgi.c: IDXGIDevice .. IDXGIDevice4 cho thiết bị D3D11, gộp chung QueryInterface
void dxgi_unwrap_device(void *d3d_device);         // gọi khi hủy ID3D11Device
void *dxgi_default_adapter(void);                   // nt_dxgi.c: IDXGIAdapter của GPU đang dùng, có một lượt giữ
