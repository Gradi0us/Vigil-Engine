// Thử bộ dịch DXIL trong máy: dxil_thu in.dxil [ra.spv] [chay [x y z]] : dịch, ghi SPIR-V; "chay" thì tạo tài nguyên theo mẫu, chạy compute, in nội dung UAV.
// dxil_thu pha in.dxil <số lần> <hạt>: lật byte ngẫu nhiên, đếm số lần dịch được và số lần báo lỗi (sập thì tiến trình chết).
// gcc -std=gnu11 -O2 -I. tests/dxil_thu.c d3d_dxil.c d3d_sm5.c d3d_spvopt.c toi_uu.c -o /tmp/dxil_thu -lvulkan -lpthread -lm
#include <vulkan/vulkan.h>
#include "../d3d.h"
__attribute__((weak)) bool wow_on; // chạy riêng ngoài engine: không có chế độ 32 bit

bool shader_dxil_entry(const void *blob, size_t size, const char *entry, const ShOpts *o, Shader *out);
static u32 rnd(u32 *r) { *r = *r * 1664525u + 1013904223u; return *r >> 8; }
static u32 lech; // byte
static bool locate(void *who, int stage, const ShRes *r, ShLoc *o) { // CBV 0.., SRV 16.., UAV 32.., sampler 48.., bộ đếm 64..; mỗi space cách 100
    (void)who; (void)stage; o->how = LOC_SET; o->binding = (u32[]){ 0, 16, 32, 48 }[r->cls] + r->reg + (r->counter && r->dim == DIM_NONE ? 32 : 0) + (r->space == ~0u ? 9 : r->space) * 100; o->array = r->count != 1; o->index = 0;
    if (r->counter >= 2) { ShRes q = *r; q.counter = r->counter == 3; q.dim = q.counter ? DIM_NONE : DIM_RAW; if (!locate(who, stage, &q, o) || o->how != LOC_SET) return false; o->index = (o->binding % 1000) * 8 + (o->binding >= 2000 ? 4 : 0); if (r->space == ~0u) o->index = r->cls * 100 + 8 * r->comp; o->binding = 3000; o->array = false; return true; } // bảng độ lệch, bật bằng LECH=1
    if (r->cls == RES_CBV && r->space == 7) { o->how = LOC_PUSH; o->offset = 16; }
    if (r->space == 8) { o->how = LOC_ADDR; o->offset = r->cls == RES_CBV ? 0 : 8; }
    if (r->space == 9) { o->binding = 900 + r->cls; o->offset = 0x80000000u | 32; o->array = true; }
    if (r->space == ~0u) { o->binding = 2000u + r->cls * 100u + r->dim * 10u + r->comp; o->array = true; } return r->reg < 1000;
}
static u8 *slurp(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(2); } u8 *b = malloc(1 << 22); *n = fread(b, 1, 1 << 22, f); fclose(f); return b; }
#define CK(x) do { VkResult r_ = (x); if (r_) { printf("LOI vulkan %d dong %d\n", r_, __LINE__); exit(3); } } while (0)
static VkDevice d; static VkPhysicalDeviceMemoryProperties mp;
static VkDeviceMemory alloc(VkMemoryRequirements q, bool addr) { VkMemoryAllocateFlagsInfo fl = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT }; u32 t = 0; while (!(q.memoryTypeBits >> t & 1) || !(mp.memoryTypes[t].propertyFlags & 2)) t++; VkDeviceMemory m; CK(vkAllocateMemory(d, &(VkMemoryAllocateInfo){ .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = addr ? &fl : NULL, .allocationSize = q.size, .memoryTypeIndex = t }, NULL, &m)); return m; }
static VkBuffer buffer(size_t n, void **map) { VkBuffer b; CK(vkCreateBuffer(d, &(VkBufferCreateInfo){ .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = n, .usage = 0x1ff | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT }, NULL, &b)); VkMemoryRequirements q; vkGetBufferMemoryRequirements(d, b, &q); VkDeviceMemory m = alloc(q, true); CK(vkBindBufferMemory(d, b, m, 0)); CK(vkMapMemory(d, m, 0, n, 0, map)); return b; }
static void run(const Shader *s, u32 gx, u32 gy, u32 gz) {
    VkInstance in; CK(vkCreateInstance(&(VkInstanceCreateInfo){ .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &(VkApplicationInfo){ .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 } }, NULL, &in));
    u32 one = 1; VkPhysicalDevice pd; vkEnumeratePhysicalDevices(in, &one, &pd); vkGetPhysicalDeviceMemoryProperties(pd, &mp); if (!one) { printf("LOI khong co Vulkan\n"); exit(3); }
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES }; VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 }; VkPhysicalDeviceVulkan11Features f11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12 }; VkPhysicalDeviceFeatures2 f = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11 }; vkGetPhysicalDeviceFeatures2(pd, &f);
    CK(vkCreateDevice(pd, &(VkDeviceCreateInfo){ .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f, .queueCreateInfoCount = 1, .pQueueCreateInfos = &(VkDeviceQueueCreateInfo){ .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &(float){ 1 } } }, NULL, &d)); VkQueue q; vkGetDeviceQueue(d, 0, 0, &q);
    VkDescriptorSetLayoutBinding lb[64]; u32 nb = 0; VkWriteDescriptorSet w[64]; memset(w, 0, sizeof w); static VkDescriptorBufferInfo bi[64]; static VkDescriptorImageInfo ii[64]; static VkBufferView bv[64]; void *maps[64]; u32 push[32] = { 0 }; float half[4] = { .5f, 1.5f, 2.5f, 3.5f }; memcpy(push + 4, half, 16); push[8] = 2; // push[8]: gốc bảng descriptor
    VkCommandPool cp; CK(vkCreateCommandPool(d, &(VkCommandPoolCreateInfo){ .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }, NULL, &cp)); VkCommandBuffer cb; CK(vkAllocateCommandBuffers(d, &(VkCommandBufferAllocateInfo){ .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1 }, &cb)); vkBeginCommandBuffer(cb, &(VkCommandBufferBeginInfo){ .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO });
    int uavs[64], nu = 0; const ShRes *ur[64]; u32 *table = NULL; if (lech) { void *tm; VkBuffer b = buffer(65536, &tm); table = tm; memset(tm, 0xff, 65536); lb[nb] = (VkDescriptorSetLayoutBinding){ .binding = 3000, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1, .stageFlags = 32 }; bi[nb] = (VkDescriptorBufferInfo){ b, 0, 65536 }; w[nb] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 3000, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi[nb] }; nb++; }
    for (int k = 0; k < s->res_n; k++) for (int ctr = 0; ctr <= (s->res[k].cls == RES_UAV && s->res[k].counter); ctr++) {
        ShRes r = s->res[k]; if (ctr) r.dim = DIM_NONE; else r.counter = 0;
        ShLoc l = { 0 }; locate(NULL, 5, &r, &l); u32 cnt = l.array ? 8 : 1; VkDescriptorType t = r.cls == RES_CBV ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : r.cls == RES_SAMPLER ? VK_DESCRIPTOR_TYPE_SAMPLER : r.dim == DIM_NONE || r.dim == DIM_RAW || r.dim == DIM_STRUCT ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : r.dim == DIM_TBUF ? (r.cls == RES_UAV ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER) : r.cls == RES_UAV ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        for (u32 e = 0; e < cnt; e++) {
            u32 x = nb + e; if (x >= 64) { printf("LOI qua nhieu binding\n"); exit(3); }
            if (t == VK_DESCRIPTOR_TYPE_SAMPLER) { CK(vkCreateSampler(d, &(VkSamplerCreateInfo){ .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .maxLod = 16, .magFilter = 1, .minFilter = 1, .compareEnable = r.compare, .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL, .addressModeU = 2, .addressModeV = 2, .addressModeW = 2 }, NULL, &ii[x].sampler)); }
            else if (t == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || t == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) { // ảnh 8 x 8: texel (x, y) = x + 8 y + 100 e, các kênh cộng 0.25
                bool u = r.cls == RES_UAV; VkFormat fm = u ? (r.comp ? VK_FORMAT_R32_UINT : VK_FORMAT_R32_SFLOAT) : r.comp ? VK_FORMAT_R32G32B32A32_UINT : VK_FORMAT_R32G32B32A32_SFLOAT; bool arr = r.dim == DIM_2DA; VkImage im; CK(vkCreateImage(d, &(VkImageCreateInfo){ .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fm, .extent = { 8, 8, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .tiling = VK_IMAGE_TILING_LINEAR, .usage = u ? VK_IMAGE_USAGE_STORAGE_BIT : VK_IMAGE_USAGE_SAMPLED_BIT, .initialLayout = VK_IMAGE_LAYOUT_PREINITIALIZED }, NULL, &im));
                VkMemoryRequirements mr; vkGetImageMemoryRequirements(d, im, &mr); VkDeviceMemory m = alloc(mr, false); CK(vkBindImageMemory(d, im, m, 0)); void *mv; CK(vkMapMemory(d, m, 0, VK_WHOLE_SIZE, 0, &mv)); u8 *p = mv; VkSubresourceLayout sl; vkGetImageSubresourceLayout(d, im, &(VkImageSubresource){ .aspectMask = 1 }, &sl); int nc = u ? 1 : 4;
                for (u32 yy = 0; yy < 8; yy++) for (u32 xx = 0; xx < 8; xx++) for (int c = 0; c < nc; c++) { float v = (float)(xx + 8 * yy + 100 * e) + .25f * (float)c; u32 iv = xx + 8 * yy + 100 * e + (u32)c * 1000; u8 *to = p + sl.offset + sl.rowPitch * yy + 4u * (xx * (u32)nc + (u32)c); if (r.comp) memcpy(to, &iv, 4); else memcpy(to, &v, 4); }
                CK(vkCreateImageView(d, &(VkImageViewCreateInfo){ .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im, .viewType = arr ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .format = fm, .subresourceRange = { 1, 0, 1, 0, 1 } }, NULL, &ii[x].imageView)); ii[x].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                vkCmdPipelineBarrier(cb, 0x4000, 0x10000, 0, 0, NULL, 0, NULL, 1, &(VkImageMemoryBarrier){ .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_HOST_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_PREINITIALIZED, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .image = im, .subresourceRange = { 1, 0, 1, 0, 1 } });
            } else { // CBV: float k * 0.5; SRV: k * 3 + 1 (hoặc float như thế nếu là typed float); UAV: 0
                VkBuffer b = buffer(4096 + 256, &maps[x]); u32 *p = maps[x]; u32 sh = lech && t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER && r.cls != RES_CBV && l.how == LOC_SET ? lech + 16 * (x % 4) : 0; if (sh) { p += sh / 4; maps[x] = p; ShRes q = r; q.counter = ctr ? 3 : 2; q.dim = DIM_NONE; ShLoc ol; locate(NULL, 5, &q, &ol); table[ol.index + e] = sh; } for (u32 k2 = 0; k2 < 1024; k2++) { float v = r.cls == RES_CBV ? (float)k2 * .5f + (float)e * 1000 : (float)k2; if (r.cls == RES_CBV || (r.cls == RES_SRV && r.dim == DIM_TBUF && !r.comp)) memcpy(&p[k2], &v, 4); else p[k2] = r.cls == RES_SRV ? k2 * 3 + 1 + e * 1000 : 0; }
                bi[x] = (VkDescriptorBufferInfo){ b, 0, 4096 + sh }; if (r.dim == DIM_TBUF && r.cls != RES_CBV) CK(vkCreateBufferView(d, &(VkBufferViewCreateInfo){ .sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, .buffer = b, .format = r.comp ? VK_FORMAT_R32_UINT : VK_FORMAT_R32_SFLOAT, .range = 4096 }, NULL, &bv[x]));
                if (l.how == LOC_ADDR) { u64 a = vkGetBufferDeviceAddress(d, &(VkBufferDeviceAddressInfo){ .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = b }); memcpy(push + l.offset / 4, &a, 8); }
                if (r.cls == RES_UAV && !e) { ur[nu] = &s->res[k]; uavs[nu++] = (int)x; }
            }
        }
        if (l.how != LOC_SET) { nb += cnt; lb[nb - 1] = (VkDescriptorSetLayoutBinding){ .binding = 5000 + nb, .descriptorType = t, .descriptorCount = 0, .stageFlags = 32 }; w[nb - 1].descriptorCount = 0; continue; }
        lb[nb] = (VkDescriptorSetLayoutBinding){ .binding = l.binding, .descriptorType = t, .descriptorCount = cnt, .stageFlags = 32 };
        w[nb] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = l.binding, .descriptorCount = cnt, .descriptorType = t, .pBufferInfo = &bi[nb], .pImageInfo = &ii[nb], .pTexelBufferView = &bv[nb] }; for (u32 e = 1; e < cnt; e++) { lb[nb + e] = (VkDescriptorSetLayoutBinding){ .binding = 6000 + nb + e, .descriptorType = t, .stageFlags = 32 }; } nb += cnt;
    }
    VkDescriptorSetLayout sl; CK(vkCreateDescriptorSetLayout(d, &(VkDescriptorSetLayoutCreateInfo){ .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = nb, .pBindings = lb }, NULL, &sl)); VkPipelineLayout pl; CK(vkCreatePipelineLayout(d, &(VkPipelineLayoutCreateInfo){ .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &sl, .pushConstantRangeCount = 1, .pPushConstantRanges = &(VkPushConstantRange){ 32, 0, 128 } }, NULL, &pl));
    VkDescriptorPoolSize ps[] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 64 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 64 }, { VK_DESCRIPTOR_TYPE_SAMPLER, 64 }, { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 64 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64 }, { VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 64 }, { VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 64 } }; VkDescriptorPool dp; CK(vkCreateDescriptorPool(d, &(VkDescriptorPoolCreateInfo){ .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 7, .pPoolSizes = ps }, NULL, &dp)); VkDescriptorSet ds; CK(vkAllocateDescriptorSets(d, &(VkDescriptorSetAllocateInfo){ .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = dp, .descriptorSetCount = 1, .pSetLayouts = &sl }, &ds));
    for (u32 k = 0; k < nb; k++) if (w[k].descriptorCount) { w[k].dstSet = ds; vkUpdateDescriptorSets(d, 1, &w[k], 0, NULL); }
    VkShaderModule sm; CK(vkCreateShaderModule(d, &(VkShaderModuleCreateInfo){ .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = s->words * 4, .pCode = s->code }, NULL, &sm)); VkPipeline pi; CK(vkCreateComputePipelines(d, NULL, 1, &(VkComputePipelineCreateInfo){ .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = pl, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = 32, .module = sm, .pName = "main" } }, NULL, &pi));
    vkCmdBindPipeline(cb, 1, pi); vkCmdBindDescriptorSets(cb, 1, pl, 0, 1, &ds, 0, NULL); vkCmdPushConstants(cb, pl, 32, 0, 128, push); vkCmdDispatch(cb, gx, gy, gz); vkCmdPipelineBarrier(cb, 0x800, 0x4000, 0, 1, &(VkMemoryBarrier){ .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT }, 0, NULL, 0, NULL); CK(vkEndCommandBuffer(cb)); CK(vkQueueSubmit(q, 1, &(VkSubmitInfo){ .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb }, NULL)); CK(vkQueueWaitIdle(q));
    for (int k = 0; k < nu; k++) { printf("UAV %u:", ur[k]->reg); for (int j = 0; j < 128; j++) printf(" %x", ((u32 *)maps[uavs[k]])[j]); printf("\n"); }
}
int main(int n, char **a) {
    if (n < 2) return 2;
    ShOpts o = { .locate = locate, .push_size = 128, .demote = true, .point_size = true, .float_controls = true }; Shader s; if (getenv("LECH")) { lech = (u32)atoi(getenv("LECH")); o.spec[2] = 1; } if (getenv("HINH")) o.spec[4] = (u32)atoi(getenv("HINH"));
    static const struct { u32 stream; const char *name; u32 index; u8 start, count, slot; } so[] = { { 0, "SV_POSITION", 0, 0, 4, 0 }, { 0, "TEXCOORD", 1, 0, 2, 0 } }; if (getenv("SO")) { o.xfb = true; o.so_decl = so; o.so_count = 2; }
    if (!strcmp(a[1], "pha")) {
        size_t len; u8 *b = slurp(a[2], &len), *c = malloc(len); int ok = 0, bad = 0; u32 r = (u32)atoi(a[4]) * 2654435761u + 1;
        #define RND (rnd(&r))
        for (int k = 0; k < atoi(a[3]); k++) { memcpy(c, b, len); size_t cut = len; int f = 1 + (int)(RND % 6); while (f--) c[RND % len] = (u8)RND; if (RND % 16 == 0) cut = RND % len; if (shader_dxil(c, cut, &o, &s)) ok++; else bad++; free(s.code); free(s.res); }
        free(b); free(c); printf("dich duoc %d, bao loi %d\n", ok, bad); return 0;
    }
    if (!strcmp(a[1], "loat")) { // nhiều tệp: chỉ dịch, ghi SPIR-V cạnh tệp nếu dịch được
        int ok = 0, bad = 0; for (int k = 2; k < n; k++) { size_t len; u8 *b = slurp(a[k], &len); fprintf(stderr, "%s\n", a[k]); if (shader_dxil(b, len, &o, &s)) { ok++; char p[512]; snprintf(p, sizeof p, "%s.spv", a[k]); FILE *f = fopen(p, "wb"); if (f) { fwrite(s.code, 4, s.words, f); fclose(f); } } else { bad++; printf("%s\n", s.err); } free(b); free(s.code); free(s.res); }
        printf("dich duoc %d, bao loi %d\n", ok, bad); return 0;
    }
    size_t len; u8 *b = slurp(a[1], &len); if (!shader_dxil_entry(b, len, getenv("ENTRY"), &o, &s)) { printf("LOI %s\n", s.err); return 1; }
    if (n > 2) { FILE *f = fopen(a[2], "wb"); fwrite(s.code, 4, s.words, f); fclose(f); }
    if (getenv("SPV")) { size_t k; free(s.code); s.code = (u32 *)(void *)slurp(getenv("SPV"), &k); s.words = k / 4; } // chạy SPIR-V do bản khác (ARM64) dịch từ cùng shader
    if (n > 3) run(&s, n > 4 ? (u32)atoi(a[4]) : 1, n > 5 ? (u32)atoi(a[5]) : 1, n > 6 ? (u32)atoi(a[6]) : 1);
    else printf("tang %d, vao %d, ra %d, patch %d, tai nguyen %d, tu %zu\n", s.stage, s.in_n, s.out_n, s.patch_n, s.res_n, s.words);
    return 0;
}
