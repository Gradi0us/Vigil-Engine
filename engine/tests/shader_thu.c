// Thử bộ dịch shader DXBC (d3d_sm5.c) ngay trên máy: tự ghép token, dịch, chạy spirv-val, rồi chạy thật bằng compute và so với giá trị tính bằng C.
// gcc -std=gnu11 -O1 -g -I. -I../core -o /tmp/shader_thu tests/shader_thu.c d3d_sm5.c d3d_spvopt.c toi_uu.c -lm -ldl -lpthread; VK_DRIVER_FILES=... /tmp/shader_thu [thư mục tạm] [số lượt shader hỏng]
// Kèm các bài viết bằng HLSL: thêm nt_d3dc.c -lpthread -no-pie -Wl,--unresolved-symbols=ignore-all. BO_ALU=1, BO_HLSL=1 để bỏ bớt.
#include "../d3d.h"
__attribute__((weak)) bool wow_on; // chạy riêng ngoài engine: không có chế độ 32 bit
#include <math.h>
#include <dlfcn.h>
#include <time.h>
__attribute__((weak)) u32 com_call(void *o, int s, int n, const u64 *a) { (void)o; (void)s; (void)n; (void)a; return 0; }
__attribute__((weak)) bool shader_dxil(const void *b, size_t n, const ShOpts *o, Shader *out) { (void)b; (void)n; (void)o; snprintf(out->err, sizeof out->err, "không có DXIL"); return false; }

static int good, bad; static const char *tmpdir = "/tmp"; static bool have_val = true, have_vk;
#define CHECK(c, ...) do { if (c) good++; else { bad++; printf("SAI "); printf(__VA_ARGS__); putchar('\n'); } } while (0)

// ---- ghép token ----
typedef struct { u32 w[4096]; int n; } Asm;
typedef struct { u32 w[12]; int n; } Tok;
enum { TEMP, INPUT, OUTPUT, XTEMP, IMM, IMM64, SAMP, RSRC, CB, ICB, LABEL, PRIMID, ODEPTH, NUL, RAST, OMASK, STREAM, CPID = 22, FORKID, JOINID, ICP, OCP, PATCH, DOMAIN_PT, UAV = 30, TGSM, TID, GID, TIDG, COVER, TIDX, GSINST };
#define XYZW 0xe4
#define X4 0
#define Y4 0x55
#define Z4 0xaa
#define W4 0xff
static u32 fb(float f) { u32 u; memcpy(&u, &f, 4); return u; }
static float bf(u32 u) { float f; memcpy(&f, &u, 4); return f; }
static Tok D(int type, int reg, int mask) { return (Tok){ { 2u | (u32)mask << 4 | (u32)type << 12 | 1u << 20, (u32)reg }, 2 }; }
static Tok S(int type, int reg, int swz) { return (Tok){ { 2u | 1 << 2 | (u32)swz << 4 | (u32)type << 12 | 1u << 20, (u32)reg }, 2 }; }
static Tok S0(int type, int swz) { return (Tok){ { 2u | 1 << 2 | (u32)swz << 4 | (u32)type << 12 }, 1 }; }
static Tok D0(int type, int mask) { return (Tok){ { 2u | (u32)mask << 4 | (u32)type << 12 }, 1 }; }
static Tok R1(int type, int reg) { return (Tok){ { (u32)type << 12 | 1u << 20, (u32)reg }, 2 }; }
static Tok null_(void) { return (Tok){ { NUL << 12 }, 1 }; }
static Tok I4(u32 a, u32 b, u32 c, u32 d) { return (Tok){ { 2 | IMM << 12, a, b, c, d }, 5 }; }
static Tok I1(u32 a) { return (Tok){ { 1 | IMM << 12, a }, 2 }; }
static Tok F4(float a, float b, float c, float d) { return I4(fb(a), fb(b), fb(c), fb(d)); }
static Tok S2(int type, u32 a, u32 b, int swz) { return (Tok){ { 2u | 1 << 2 | (u32)swz << 4 | (u32)type << 12 | 2u << 20, a, b }, 3 }; }
static Tok D2(int type, u32 a, u32 b, int mask) { return (Tok){ { 2u | (u32)mask << 4 | (u32)type << 12 | 2u << 20, a, b }, 3 }; }
static Tok S2r(int type, u32 a, u32 b, int swz, int treg, int comp) { return (Tok){ { 2u | 1 << 2 | (u32)swz << 4 | (u32)type << 12 | 2u << 20 | 3u << 25, a, b, 2 | 2 << 2 | (u32)comp << 4 | 1u << 20, (u32)treg }, 5 }; } // [a][b + r.comp]
static Tok D2r(int type, u32 a, u32 b, int mask, int treg, int comp) { Tok t = S2r(type, a, b, 0, treg, comp); t.w[0] = (t.w[0] & ~0xffcu) | (u32)mask << 4; return t; }
static Tok S1r(int type, u32 a, int swz, int treg, int comp) { return (Tok){ { 2u | 1 << 2 | (u32)swz << 4 | (u32)type << 12 | 1u << 20 | 3u << 22, a, 2 | 2 << 2 | (u32)comp << 4 | 1u << 20, (u32)treg }, 4 }; }
static Tok mod(Tok t, int m) { t.w[0] |= 1u << 31; memmove(t.w + 2, t.w + 1, (size_t)(t.n - 1) * 4); t.w[1] = 1 | (u32)m << 6; t.n++; return t; } // 1 âm, 2 trị tuyệt đối
#define TOKS(...) (Tok[]){ __VA_ARGS__ }, (int)(sizeof((Tok[]){ __VA_ARGS__ }) / sizeof(Tok))
static void opx(Asm *a, u32 code, const Tok *t, int n, const u32 *tail, int nt) {
    int at = a->n; a->w[a->n++] = code; for (int k = 0; k < n; k++) { memcpy(a->w + a->n, t[k].w, (size_t)t[k].n * 4); a->n += t[k].n; }
    for (int k = 0; k < nt; k++) a->w[a->n++] = tail[k];
    a->w[at] |= (u32)(a->n - at) << 24;
}
#define OP(a, code, ...) opx(a, code, TOKS(__VA_ARGS__), NULL, 0)
#define OPT(a, code, tok, ...) opx(a, code, (Tok[]){ tok }, 1, (u32[]){ __VA_ARGS__ }, (int)(sizeof((u32[]){ __VA_ARGS__ }) / 4))
#define RAWOP(a, code, ...) opx(a, code, NULL, 0, (u32[]){ __VA_ARGS__ }, (int)(sizeof((u32[]){ __VA_ARGS__ }) / 4))
#define OP0(a, code) opx(a, code, NULL, 0, NULL, 0)
typedef struct { const char *name; u32 index, sysval, type, reg; u8 mask, used, stream; } Sig;
static void p32(u8 *b, size_t *n, u32 v) { memcpy(b + *n, &v, 4); *n += 4; }
static size_t put_sig(u8 *b, const Sig *s, int n, bool stream) {
    size_t at = 0; u32 step = stream ? 28 : 24, names = 8 + step * (u32)n; p32(b, &at, (u32)n); p32(b, &at, 8);
    for (int k = 0; k < n; k++) { if (stream) p32(b, &at, s[k].stream); p32(b, &at, names); p32(b, &at, s[k].index); p32(b, &at, s[k].sysval); p32(b, &at, s[k].type); p32(b, &at, s[k].reg); p32(b, &at, s[k].mask | (u32)s[k].used << 8); size_t l = strlen(s[k].name) + 1; memcpy(b + names, s[k].name, l); names += (u32)l; }
    return (names + 3) & ~3u;
}
static u8 box[65536]; static size_t box_n;
static void make(u32 kind, u32 ver, const Asm *a, const Sig *in, int nin, const Sig *out, int nout, const Sig *pc, int npc) { // hộp DXBC vào box
    static u8 part[4][20000]; size_t len[4]; const char *tag[4] = { "ISGN", "OSGN", "PCSG", "SHEX" }; bool st = false; for (int k = 0; k < nout; k++) st |= out[k].stream > 0;
    if (st) tag[1] = "OSG5";
    memset(part, 0, sizeof part); len[0] = put_sig(part[0], in, nin, false); len[1] = put_sig(part[1], out, nout, st); len[2] = put_sig(part[2], pc, npc, false);
    size_t n = 0; p32(part[3], &n, kind << 16 | ver); p32(part[3], &n, (u32)a->n + 2); memcpy(part[3] + n, a->w, (size_t)a->n * 4); len[3] = n + (size_t)a->n * 4;
    memset(box, 0, sizeof box); memcpy(box, "DXBC", 4); n = 20; p32(box, &n, 1); size_t tot = 32 + 16; for (int k = 0; k < 4; k++) tot += 8 + len[k];
    p32(box, &n, (u32)tot); p32(box, &n, 4); size_t at = 48; for (int k = 0; k < 4; k++) { p32(box, &n, (u32)at); at += 8 + len[k]; }
    for (int k = 0; k < 4; k++) { memcpy(box + n, tag[k], 4); n += 4; p32(box, &n, (u32)len[k]); memcpy(box + n, part[k], len[k]); n += len[k]; }
    box_n = n;
}

// ---- dịch ----
static bool loc_plain(void *who, int stage, const ShRes *r, ShLoc *l) { (void)who; (void)stage; *l = (ShLoc){ LOC_SET, 0, r->cls * 16u + r->reg + (r->dim == DIM_NONE && r->cls == RES_UAV && r->counter ? 64 : 0), 0, 0, r->count != 1 }; if (l->array) { l->binding = r->cls * 16u + r->reg; } return r->reg < 16 || r->count != 1; }
static ShOpts opts = { .locate = loc_plain, .demote = true };
#define OFF_BIND 200
static bool (*off_inner)(void *who, int stage, const ShRes *r, ShLoc *l);
static bool loc_off(void *who, int stage, const ShRes *r, ShLoc *l) { // thêm bảng độ lệch (spec[2]): mỗi tài nguyên 8 ô, theo binding
    if (r->dim != DIM_NONE || r->counter < 2) return off_inner(who, stage, r, l);
    ShRes q = *r; q.counter = r->counter == 3; q.dim = q.counter ? DIM_NONE : DIM_RAW; if (!off_inner(who, stage, &q, l) || l->how != LOC_SET) return false;
    *l = (ShLoc){ LOC_SET, 0, OFF_BIND, l->binding * 8 + l->index, l->offset, false }; return true;
}
static bool valid(const Shader *s, const char *name) {
    if (!have_val) return true;
    char path[300], cmd[700]; snprintf(path, sizeof path, "%s/shader_thu.spv", tmpdir); FILE *f = fopen(path, "wb"); if (!f) return false;
    fwrite(s->code, 4, s->words, f); fclose(f); snprintf(cmd, sizeof cmd, "spirv-val --target-env vulkan1.3 '%s' 2>&1", path); FILE *p = popen(cmd, "r"); if (!p) return false;
    char out[2000]; size_t n = fread(out, 1, sizeof out - 1, p); out[n] = 0; int rc = pclose(p); if (rc) { printf("spirv-val %s: %s\n", name, out); snprintf(cmd, sizeof cmd, "cp '%s' '%s/loi_%s.spv'", path, tmpdir, name); if (system(cmd)) return false; }
    return rc == 0;
}
static u8 fuzz_box[6][65536]; static size_t fuzz_len[6]; static int fuzz_n; // giữ vài shader thật để làm hỏng ở phép thử cuối
static bool xlate(Shader *s, const char *name) {
    static const char *const want[6] = { "bo_nho", "chi_so", "anh2", "gs", "hs", "ds" }; for (int k = 0; k < 6; k++) if (!strcmp(name, want[k]) && fuzz_n < 6) { memcpy(fuzz_box[fuzz_n], box, box_n); fuzz_len[fuzz_n++] = box_n; }
    if (!shader_dxbc(box, box_n, &opts, s)) { CHECK(false, "%s: không dịch được: %s", name, s->err); return false; }
    if (getenv("LUU")) { char p[300]; snprintf(p, sizeof p, "%s/%s.spv", tmpdir, name); FILE *f = fopen(p, "wb"); if (f) { fwrite(s->code, 4, s->words, f); fclose(f); } } // giữ lại để đo lớp rút gọn
    bool v = valid(s, name); CHECK(v, "%s: spirv-val chê", name); return v;
}

// ---- Vulkan tối thiểu ----
#define VKI(X) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceMemoryProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceProperties)
#define VKD(X) X(vkGetDeviceQueue) X(vkCreateBuffer) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkBindBufferMemory) X(vkMapMemory) X(vkCreateBufferView) X(vkCreateImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) X(vkCreateSampler) \
    X(vkCreateShaderModule) X(vkCreateDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkCreateComputePipelines) X(vkCreateGraphicsPipelines) X(vkCreateDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdDispatch) X(vkCmdPipelineBarrier) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdPushConstants) X(vkEndCommandBuffer) X(vkQueueSubmit) X(vkQueueWaitIdle) X(vkResetCommandBuffer) X(vkDestroyShaderModule) X(vkDestroyPipeline) X(vkDestroyPipelineLayout) \
    X(vkDestroyDescriptorSetLayout) X(vkDestroyDescriptorPool) X(vkGetBufferDeviceAddress) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdDraw) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdBindVertexBuffers) X(vkCmdBindTransformFeedbackBuffersEXT) X(vkCmdBeginTransformFeedbackEXT) X(vkCmdEndTransformFeedbackEXT)
#define X(n) static PFN_##n n;
VKI(X) VKD(X)
#undef X
static VkDevice dev; static VkQueue queue; static VkCommandBuffer cmd; static VkPhysicalDeviceMemoryProperties mp;
typedef struct { VkBuffer b; u32 *p; u64 size, addr; VkBufferView v; u32 delta; } VBuf; // delta: nội dung bắt đầu lệch chừng này byte (p đã dời theo)
static VBuf bin, bout, bstr, bcnt, bcb, btyp, butyp, bpix, boff; static VkImageView tex_view, arr_view, uimg_view; static VkImage uimg; static VkSampler smp, smpc;
static u32 memtype(u32 bits, u32 want) { for (u32 k = 0; k < mp.memoryTypeCount; k++) if (bits >> k & 1 && (mp.memoryTypes[k].propertyFlags & want) == want) return k; return 0; }
static VBuf mkbuf(u64 size, VkFormat f, bool stor) {
    VBuf b = { .size = size }; size += 256; VkBufferCreateInfo i = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, 0x1ff | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT, 0, 0, NULL }; vkCreateBuffer(dev, &i, NULL, &b.b);
    VkMemoryRequirements r; vkGetBufferMemoryRequirements(dev, b.b, &r); VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo a = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, r.size, memtype(r.memoryTypeBits, 6) }; VkDeviceMemory m; vkAllocateMemory(dev, &a, NULL, &m); vkBindBufferMemory(dev, b.b, m, 0); vkMapMemory(dev, m, 0, size, 0, (void **)&b.p); memset(b.p, 0, size);
    VkBufferDeviceAddressInfo ai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, b.b }; b.addr = vkGetBufferDeviceAddress(dev, &ai);
    if (f) { VkBufferViewCreateInfo v = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, b.b, f, 0, size - 256 }; vkCreateBufferView(dev, &v, NULL, &b.v); }
    (void)stor; return b;
}
static void cbegin(void) { vkResetCommandBuffer(cmd, 0); VkCommandBufferBeginInfo b = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; vkBeginCommandBuffer(cmd, &b); }
static void cend(void) { vkEndCommandBuffer(cmd); VkSubmitInfo s = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd }; vkQueueSubmit(queue, 1, &s, 0); vkQueueWaitIdle(queue); }
static void to_layout(VkImage i, VkImageLayout a, VkImageLayout b, u32 mips, u32 layers) { VkImageMemoryBarrier m = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0xffff, 0xffff, a, b, ~0u, ~0u, i, { 1, 0, mips, 0, layers } }; m.srcAccessMask = m.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &m); }
static VkImage mkimg(u32 w, u32 h, u32 mips, u32 layers, VkFormat f, u32 use, VkImageViewType vt, VkImageView *view) {
    VkImageCreateInfo i = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = f, .extent = { w, h, 1 }, .mipLevels = mips, .arrayLayers = layers, .samples = 1, .usage = use | 3 }; VkImage im; vkCreateImage(dev, &i, NULL, &im); VkMemoryRequirements r; vkGetImageMemoryRequirements(dev, im, &r);
    VkMemoryAllocateInfo a = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, r.size, memtype(r.memoryTypeBits, 0) }; VkDeviceMemory m; vkAllocateMemory(dev, &a, NULL, &m); vkBindImageMemory(dev, im, m, 0);
    VkImageViewCreateInfo v = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im, .viewType = vt, .format = f, .subresourceRange = { 1, 0, mips, 0, layers } }; vkCreateImageView(dev, &v, NULL, view); return im;
}
static float texel(int mip, int layer, int x, int y, int c) { return (float)(mip * 1000 + layer * 100 + y * 10 + x) + (float)c * 0.25f; }
static bool vk_start(void) {
    void *l = dlopen("libvulkan.so.1", RTLD_NOW); if (!l) return false;
    PFN_vkGetInstanceProcAddr gp = (PFN_vkGetInstanceProcAddr)dlsym(l, "vkGetInstanceProcAddr"); PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gp(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 }; VkInstanceCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance inst; if (ci(&ii, NULL, &inst)) return false;
#define X(n) n = (PFN_##n)gp(inst, #n);
    VKI(X)
#undef X
    u32 n = 1; VkPhysicalDevice ph; if (vkEnumeratePhysicalDevices(inst, &n, &ph) < 0 || !n) return false;
    vkGetPhysicalDeviceMemoryProperties(ph, &mp); VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(ph, &pr); printf("Vulkan: %s\n", pr.deviceName);
    VkPhysicalDeviceTransformFeedbackFeaturesEXT tf = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT };
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = &tf }; VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 }; VkPhysicalDeviceVulkan11Features f11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceFeatures2 f = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11 }; vkGetPhysicalDeviceFeatures2(ph, &f);
    float one = 1; const char *ext[] = { "VK_EXT_transform_feedback" }; VkDeviceQueueCreateInfo q = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &one }; VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f, .queueCreateInfoCount = 1, .pQueueCreateInfos = &q, .enabledExtensionCount = 1, .ppEnabledExtensionNames = ext }; if (vkCreateDevice(ph, &di, NULL, &dev)) return false;
#define X(n) n = (PFN_##n)vkGetDeviceProcAddr(dev, #n);
    VKD(X)
#undef X
    vkGetDeviceQueue(dev, 0, 0, &queue); VkCommandPoolCreateInfo cp = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 2, 0 }; VkCommandPool pool; vkCreateCommandPool(dev, &cp, NULL, &pool); VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 }; vkAllocateCommandBuffers(dev, &ca, &cmd);
    bin = mkbuf(65536, 0, true); bout = mkbuf(65536, 0, true); bstr = mkbuf(4096, 0, true); bcnt = mkbuf(256, 0, true); bcb = mkbuf(65536, 0, false); btyp = mkbuf(1024, VK_FORMAT_R32G32B32A32_SFLOAT, false); butyp = mkbuf(1024, VK_FORMAT_R32_UINT, true); bpix = mkbuf(65536 * 4, 0, false); boff = mkbuf(8192, 0, true);
    VkImage tx = mkimg(4, 4, 3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_VIEW_TYPE_2D, &tex_view), ar = mkimg(4, 4, 1, 3, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_VIEW_TYPE_2D_ARRAY, &arr_view); uimg = mkimg(4, 4, 1, 1, VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_STORAGE_BIT, VK_IMAGE_VIEW_TYPE_2D, &uimg_view);
    float *p = (float *)bpix.p; VkBufferImageCopy rg[6]; u64 at = 0; int k = 0;
    for (int mip = 0; mip < 3; mip++) { int w = 4 >> mip; rg[k++] = (VkBufferImageCopy){ at, 0, 0, { 1, (u32)mip, 0, 1 }, { 0, 0, 0 }, { (u32)w, (u32)w, 1 } }; for (int y = 0; y < w; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 4; c++, at += 4) *p++ = texel(mip, 0, x, y, c); }
    rg[k++] = (VkBufferImageCopy){ at, 0, 0, { 1, 0, 0, 3 }, { 0, 0, 0 }, { 4, 4, 1 } }; for (int ly = 0; ly < 3; ly++) for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) for (int c = 0; c < 4; c++) *p++ = texel(0, ly, x, y, c);
    cbegin(); to_layout(tx, 0, 7, 3, 1); to_layout(ar, 0, 7, 1, 3); to_layout(uimg, 0, 1, 1, 1); vkCmdCopyBufferToImage(cmd, bpix.b, tx, 7, 3, rg); vkCmdCopyBufferToImage(cmd, bpix.b, ar, 7, 1, rg + 3); to_layout(tx, 7, 1, 3, 1); to_layout(ar, 7, 1, 1, 3); cend();
    VkSamplerCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = 1, .minFilter = 1, .mipmapMode = 1, .addressModeU = 0, .addressModeV = 0, .addressModeW = 0, .maxLod = 10 }; vkCreateSampler(dev, &si, NULL, &smp); si.compareEnable = 1; si.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL; si.magFilter = si.minFilter = 0; vkCreateSampler(dev, &si, NULL, &smpc);
    return true;
}
static VkImageView more[16]; // ảnh các loại khác, theo DIM_*
static void mkmore(int dim, VkImageType t, u32 w, u32 h, u32 d, u32 layers, u32 samples, VkImageViewType vt) { // nội dung texel(0, lớp hay z, x, y, kênh); ảnh nhiều mẫu thì xóa thành (5, 6, 7, 8)
    VkImageCreateInfo i = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .flags = dim == DIM_CUBE || dim == DIM_CUBEA ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0, .imageType = t, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .extent = { w, h, d }, .mipLevels = 1, .arrayLayers = layers, .samples = samples, .usage = 7 | (samples > 1 ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0) }; VkImage im; if (vkCreateImage(dev, &i, NULL, &im)) return;
    VkMemoryRequirements r; vkGetImageMemoryRequirements(dev, im, &r); VkMemoryAllocateInfo a = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, r.size, memtype(r.memoryTypeBits, 0) }; VkDeviceMemory m; vkAllocateMemory(dev, &a, NULL, &m); vkBindImageMemory(dev, im, m, 0);
    float *p = (float *)bpix.p; for (u32 z = 0; z < d * layers; z++) for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) for (int c = 0; c < 4; c++) *p++ = texel(0, (int)z, (int)x, (int)y, c);
    VkBufferImageCopy rg = { 0, 0, 0, { 1, 0, 0, layers }, { 0, 0, 0 }, { w, h, d } }; cbegin(); to_layout(im, 0, 7, 1, layers);
    if (samples == 1) vkCmdCopyBufferToImage(cmd, bpix.b, im, 7, 1, &rg); else { PFN_vkCmdClearColorImage clr = (PFN_vkCmdClearColorImage)vkGetDeviceProcAddr(dev, "vkCmdClearColorImage"); clr(cmd, im, 7, &(VkClearColorValue){ { 5, 6, 7, 8 } }, 1, &(VkImageSubresourceRange){ 1, 0, 1, 0, layers }); }
    to_layout(im, 7, 1, 1, layers); cend(); VkImageViewCreateInfo v = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im, .viewType = vt, .format = i.format, .subresourceRange = { 1, 0, 1, 0, layers } }; vkCreateImageView(dev, &v, NULL, &more[dim]);
}
static double t_pipe, t_run; static int n_pipe; // thời gian dựng pipeline và chạy, để so trước và sau lớp rút gọn
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
typedef struct { VkDescriptorSetLayout dl; VkPipelineLayout pl; VkDescriptorPool pool; VkDescriptorSet set; } Bind;
static u32 push[32]; static u32 push_n;
static Bind bind_res(Shader *const *s, int n) { // bố cục và descriptor suy từ danh sách tài nguyên của các shader
    Bind b; VkDescriptorSetLayoutBinding lb[64]; VkWriteDescriptorSet w[256]; VkDescriptorBufferInfo bi[256]; VkDescriptorImageInfo im[256]; int nb = 0, nw = 0;
    for (int q = 0; q < n; q++) for (int k = 0; k < s[q]->res_n; k++) for (int cnt = 0; cnt < 1 + s[q]->res[k].counter; cnt++) {
        ShRes r = s[q]->res[k]; if (cnt) r.dim = DIM_NONE;
        ShLoc l; opts.locate(NULL, 0, &r, &l); if (l.how != LOC_SET) continue;
        u32 count = l.array ? 4 : 1; bool dup = false; for (int j = 0; j < nb; j++) dup |= lb[j].binding == l.binding; if (dup) continue;
        VkDescriptorType t = r.cls == RES_CBV ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : r.cls == RES_SAMPLER ? VK_DESCRIPTOR_TYPE_SAMPLER : r.dim == DIM_RAW || r.dim == DIM_STRUCT || cnt ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : r.dim == DIM_TBUF ? (r.cls == RES_UAV ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER) : r.cls == RES_UAV ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        lb[nb++] = (VkDescriptorSetLayoutBinding){ l.binding, t, count, VK_SHADER_STAGE_ALL, NULL };
        for (u32 e = 0; e < count; e++) {
            VBuf *v = cnt ? &bcnt : r.cls == RES_CBV ? &bcb : r.cls == RES_SRV ? &bin : r.dim == DIM_STRUCT ? &bstr : &bout; u64 off = l.array ? e * 256 : 0; bi[nw] = (VkDescriptorBufferInfo){ v->b, off, v->size - off }; if (opts.spec[2] && t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) { bi[nw].offset -= e * 16; bi[nw].range += e * 16 + v->delta; boff.p[l.binding * 8 + e] = e * 16 + v->delta; } if (opts.spec[2] & 2 && r.dim == DIM_TBUF && !cnt) boff.p[l.binding * 8 + e] = r.cls == RES_UAV ? butyp.delta : btyp.delta / 4; // buffer có định dạng: số phần tử nhân 4 if (t == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) bi[nw].range = v->size - off;
            im[nw] = (VkDescriptorImageInfo){ r.compare ? smpc : smp, r.cls == RES_UAV ? uimg_view : r.dim == DIM_2DA ? arr_view : more[r.dim] ? more[r.dim] : tex_view, 1 };
            w[nw] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, 0, l.binding, e, 1, t, &im[nw], &bi[nw], r.cls == RES_UAV ? &butyp.v : &btyp.v }; nw++;
        }
    }
    if (opts.spec[2]) { lb[nb++] = (VkDescriptorSetLayoutBinding){ OFF_BIND, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL, NULL }; bi[nw] = (VkDescriptorBufferInfo){ boff.b, 0, boff.size }; w[nw] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, 0, OFF_BIND, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &bi[nw], NULL }; nw++; }
    VkDescriptorSetLayoutCreateInfo di = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, (u32)nb, lb }; vkCreateDescriptorSetLayout(dev, &di, NULL, &b.dl); VkPushConstantRange pr = { VK_SHADER_STAGE_ALL, 0, push_n * 4 };
    VkPipelineLayoutCreateInfo pi = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &b.dl, push_n ? 1 : 0, &pr }; vkCreatePipelineLayout(dev, &pi, NULL, &b.pl);
    VkDescriptorPoolSize ps[11]; for (u32 k = 0; k < 11; k++) ps[k] = (VkDescriptorPoolSize){ k, 64 };
    VkDescriptorPoolCreateInfo dp = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 11, ps }; vkCreateDescriptorPool(dev, &dp, NULL, &b.pool); VkDescriptorSetAllocateInfo da = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, b.pool, 1, &b.dl }; vkAllocateDescriptorSets(dev, &da, &b.set);
    for (int k = 0; k < nw; k++) w[k].dstSet = b.set;
    vkUpdateDescriptorSets(dev, (u32)nw, w, 0, NULL); return b;
}
static void unbind(Bind *b) { vkDestroyDescriptorPool(dev, b->pool, NULL); vkDestroyPipelineLayout(dev, b->pl, NULL); vkDestroyDescriptorSetLayout(dev, b->dl, NULL); }
static VkShaderModule module(const Shader *s) { VkShaderModuleCreateInfo i = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, s->words * 4, s->code }; VkShaderModule m = 0; vkCreateShaderModule(dev, &i, NULL, &m); return m; }
static bool run_cs(Shader *s, u32 groups) {
    if (!have_vk) return false;
    Bind b = bind_res(&s, 1); VkShaderModule m = module(s); VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", NULL }, b.pl, 0, 0 }; VkPipeline p = 0; double t0 = now_ms(); vkCreateComputePipelines(dev, 0, 1, &ci, NULL, &p); t_pipe += now_ms() - t0; n_pipe++; if (!p) return false;
    t0 = now_ms(); cbegin(); vkCmdBindPipeline(cmd, 1, p); vkCmdBindDescriptorSets(cmd, 1, b.pl, 0, 1, &b.set, 0, NULL); if (push_n) vkCmdPushConstants(cmd, b.pl, VK_SHADER_STAGE_ALL, 0, push_n * 4, push);
    vkCmdDispatch(cmd, groups, 1, 1); cend(); t_run += now_ms() - t0; vkDestroyPipeline(dev, p, NULL); vkDestroyShaderModule(dev, m, NULL); unbind(&b); return true;
}

// ---- từng lệnh ALU ----
enum { ADD = 0, AND = 1, BREAK, BREAKC, CALL, CALLC, CASE, CONTINUE, CONTINUEC, CUT, DEFAULT, RTX, RTY, DISCARD, DIV, DP2, DP3, DP4, ELSE, EMIT, EMITCUT, ENDIF, ENDLOOP, ENDSWITCH, EQ, EXP, FRC, FTOI, FTOU, GE, IADD, IF, IEQ, IGE, ILT, IMAD, IMAX, IMIN, IMUL, INE, INEG, ISHL, ISHR, ITOF, LABEL_, LD, LD_MS,
    LOG, LOOP, LT, MAD, MIN_, MAX_, CUSTOM, MOV, MOVC, MUL, NE, NOP, NOT, OR, RESINFO, RET, RETC, RNE, RNI, RPI, RZ, RSQ, SAMPLE, SAMPLE_C, SAMPLE_C_LZ, SAMPLE_L, SAMPLE_D, SAMPLE_B, SQRT, SWITCH, SINCOS, UDIV, ULT, UGE, UMUL, UMAD, UMAX, UMIN, USHR, UTOF, XOR, DCL_RES, DCL_CB, DCL_SAMPLER, DCL_RANGE, DCL_TOPO, DCL_PRIM, DCL_MAXV,
    DCL_IN, DCL_IN_SGV, DCL_IN_SIV, DCL_IN_PS, DCL_IN_PS_SGV, DCL_IN_PS_SIV, DCL_OUT, DCL_OUT_SGV, DCL_OUT_SIV, DCL_TEMPS, DCL_XTEMP, DCL_FLAGS, LOD = 108, GATHER4, SAMPLE_POS, SAMPLE_INFO, HS_DECLS = 113, HS_CP, HS_FORK, HS_JOIN, EMIT_S, CUT_S, BUFINFO = 121, GATHER4_C = 126, GATHER4_PO, GATHER4_PO_C, RCP, F32TOF16, F16TOF32,
    UADDC, USUBB, COUNTBITS, FBHI, FBLO, FBSHI, UBFE, IBFE, BFI, BFREV, SWAPC, DCL_STREAM, DCL_CP_IN = 147, DCL_CP_OUT, DCL_DOMAIN, DCL_PART, DCL_TESSPRIM, DCL_MAXTESS, DCL_FORKN, DCL_JOINN, DCL_GROUP, DCL_UAV_TYPED, DCL_UAV_RAW, DCL_UAV_STR, DCL_TGSM_RAW, DCL_TGSM_STR, DCL_RAW, DCL_STR, LD_UAV, STORE_UAV, LD_RAW, STORE_RAW, LD_STR, STORE_STR,
    A_AND, A_OR, A_XOR, A_CMP, A_IADD, A_IMAX, A_IMIN, A_UMAX, A_UMIN, ALLOC, CONSUME, I_IADD, I_AND, I_OR, I_XOR, I_EXCH, I_CMP, I_IMAX, I_IMIN, I_UMAX, I_UMIN, SYNC, DADD, DMAX, DMIN, DMUL, DEQ, DGE, DLT, DNE, DMOV, DMOVC, DTOF, FTOD, EVAL_SNAP, EVAL_SAMP, EVAL_CENT, DCL_GSINST, DDIV = 210, DFMA, DRCP, MSAD, DTOI, DTOU, ITOD, UTOD };
#define SAT (1u << 13)
#define NZ (1u << 18)
static u32 fmin_(u32 a, u32 b) { return isnan(bf(a)) ? b : isnan(bf(b)) ? a : bf(a) < bf(b) ? a : b; } static u32 fmax_(u32 a, u32 b) { return isnan(bf(a)) ? b : isnan(bf(b)) ? a : bf(a) > bf(b) ? a : b; }
static float half(u32 h) { int e = h >> 10 & 31; float m = (float)(h & 1023), v = e == 31 ? (m ? NAN : INFINITY) : e ? ldexpf(1 + m / 1024, e - 15) : ldexpf(m, -24); return h >> 15 & 1 ? -v : v; }
static u32 rev(u32 x) { u32 r = 0; for (int k = 0; k < 32; k++) r |= (x >> k & 1) << (31 - k); return r; }
static u32 ref(int op, const u32 *s, u32 *d1) { // một thành phần; d1: đích thứ hai
    float a = bf(s[0]), b = bf(s[1]), c = bf(s[2]); u32 x = s[0], y = s[1], z = s[2]; i32 i = (i32)x, j = (i32)y; u64 p;
#define M(c) ((c) ? ~0u : 0)
    switch (op) {
        case ADD: return fb(a + b); case MUL: return fb(a * b); case DIV: return fb(a / b); case MAD: { float t = a * b; return fb(t + c); } case MIN_: return fmin_(x, y); case MAX_: return fmax_(x, y);
        case EXP: return fb(exp2f(a)); case LOG: return fb(log2f(a)); case FRC: return fb(a - floorf(a)); case RSQ: return fb(1 / sqrtf(a)); case SQRT: return fb(sqrtf(a)); case RCP: return fb(1 / a); case RNE: return fb(rintf(a)); case RNI: return fb(floorf(a)); case RPI: return fb(ceilf(a)); case RZ: return fb(truncf(a));
        case LT: return M(a < b); case GE: return M(a >= b); case EQ: return M(a == b); case NE: return M(a != b); case ILT: return M(i < j); case IGE: return M(i >= j); case IEQ: return M(i == j); case INE: return M(i != j); case ULT: return M(x < y); case UGE: return M(x >= y);
        case IADD: return x + y; case AND: return x & y; case OR: return x | y; case XOR: return x ^ y; case NOT: return ~x; case INEG: return 0 - x; case IMAX: return i > j ? x : y; case IMIN: return i < j ? x : y; case UMAX: return x > y ? x : y; case UMIN: return x < y ? x : y;
        case ISHL: return x << (y & 31); case ISHR: return (u32)(i >> (y & 31)); case USHR: return x >> (y & 31); case IMAD: case UMAD: return x * y + z;
        case FTOI: return isnan(a) ? 0 : a >= 2147483648.0f ? 0x7fffffff : a <= -2147483648.0f ? 0x80000000 : (u32)(i32)a; case FTOU: return isnan(a) || a <= 0 ? 0 : a >= 4294967296.0f ? ~0u : (u32)a; case ITOF: return fb((float)i); case UTOF: return fb((float)x);
        case MOV: return x; case MOVC: return x ? y : z; case COUNTBITS: return (u32)__builtin_popcount(x); case BFREV: return rev(x); case FBLO: return x ? (u32)__builtin_ctz(x) : ~0u; case FBHI: return x ? (u32)__builtin_clz(x) : ~0u; case FBSHI: { u32 t = i < 0 ? ~x : x; return t ? (u32)__builtin_clz(t) : ~0u; }
        case UBFE: x &= 31; y &= 31; return !x ? 0 : x + y < 32 ? z << (32 - x - y) >> (32 - x) : z >> y; case IBFE: x &= 31; y &= 31; return !x ? 0 : x + y < 32 ? (u32)((i32)(z << (32 - x - y)) >> (32 - x)) : (u32)((i32)z >> y);
        case BFI: { u32 m = ((1u << (x & 31)) - 1) << (y & 31); return ((z << (y & 31)) & m) | (s[3] & ~m); } case F16TOF32: return fb(half(x & 0xffff));
        case MSAD: { u32 t = z; for (int k = 0; k < 32; k += 8) { int r = x >> k & 255, q = y >> k & 255; if (r) t += (u32)abs(r - q); } return t; }
        case IMUL: p = (u64)((i64)i * j); *d1 = (u32)p; return (u32)(p >> 32); case UMUL: p = (u64)x * y; *d1 = (u32)p; return (u32)(p >> 32); case UDIV: *d1 = y ? x % y : ~0u; return y ? x / y : ~0u;
        case UADDC: *d1 = x + y < x; return x + y; case USUBB: *d1 = x < y; return x - y; case SINCOS: *d1 = fb(cosf(a)); return fb(sinf(a)); case SWAPC: *d1 = x ? y : z; return x ? z : y;
    }
    return 0;
}
static const struct { const char *name; u8 op, nsrc, ndst; char kind; int ulp; } alus[] = { // kind f: toán hạng thực; i: nguyên; m: lẫn (mov)
    { "add", ADD, 2, 1, 'f', 0 }, { "mul", MUL, 2, 1, 'f', 0 }, { "div", DIV, 2, 1, 'f', 2 }, { "mad", MAD, 3, 1, 'f', 0 }, { "min", MIN_, 2, 1, 'f', 0 }, { "max", MAX_, 2, 1, 'f', 0 }, { "exp", EXP, 1, 1, 'f', 64 }, { "log", LOG, 1, 1, 'f', 64 }, { "frc", FRC, 1, 1, 'f', 0 }, { "rsq", RSQ, 1, 1, 'f', 4 }, { "sqrt", SQRT, 1, 1, 'f', 4 }, { "rcp", RCP, 1, 1, 'f', 2 },
    { "round_ne", RNE, 1, 1, 'f', 0 }, { "round_ni", RNI, 1, 1, 'f', 0 }, { "round_pi", RPI, 1, 1, 'f', 0 }, { "round_z", RZ, 1, 1, 'f', 0 }, { "sincos", SINCOS, 1, 2, 'f', -1 }, { "ftoi", FTOI, 1, 1, 'f', 0 }, { "ftou", FTOU, 1, 1, 'f', 0 }, { "lt", LT, 2, 1, 'f', 0 }, { "ge", GE, 2, 1, 'f', 0 }, { "eq", EQ, 2, 1, 'f', 0 }, { "ne", NE, 2, 1, 'f', 0 }, { "mov", MOV, 1, 1, 'm', 0 }, { "movc", MOVC, 3, 1, 'm', 0 }, { "swapc", SWAPC, 3, 2, 'm', 0 },
    { "ilt", ILT, 2, 1, 'i', 0 }, { "ige", IGE, 2, 1, 'i', 0 }, { "ieq", IEQ, 2, 1, 'i', 0 }, { "ine", INE, 2, 1, 'i', 0 }, { "ult", ULT, 2, 1, 'i', 0 }, { "uge", UGE, 2, 1, 'i', 0 }, { "iadd", IADD, 2, 1, 'i', 0 }, { "and", AND, 2, 1, 'i', 0 }, { "or", OR, 2, 1, 'i', 0 }, { "xor", XOR, 2, 1, 'i', 0 }, { "not", NOT, 1, 1, 'i', 0 }, { "ineg", INEG, 1, 1, 'i', 0 }, { "imax", IMAX, 2, 1, 'i', 0 }, { "imin", IMIN, 2, 1, 'i', 0 }, { "umax", UMAX, 2, 1, 'i', 0 }, { "umin", UMIN, 2, 1, 'i', 0 },
    { "ishl", ISHL, 2, 1, 'i', 0 }, { "ishr", ISHR, 2, 1, 'i', 0 }, { "ushr", USHR, 2, 1, 'i', 0 }, { "imad", IMAD, 3, 1, 'i', 0 }, { "umad", UMAD, 3, 1, 'i', 0 }, { "imul", IMUL, 2, 2, 'i', 0 }, { "umul", UMUL, 2, 2, 'i', 0 }, { "udiv", UDIV, 2, 2, 'i', 0 }, { "uaddc", UADDC, 2, 2, 'i', 0 }, { "usubb", USUBB, 2, 2, 'i', 0 }, { "itof", ITOF, 1, 1, 'i', 0 }, { "utof", UTOF, 1, 1, 'i', 0 }, { "f16tof32", F16TOF32, 1, 1, 'i', 0 },
    { "countbits", COUNTBITS, 1, 1, 'i', 0 }, { "bfrev", BFREV, 1, 1, 'i', 0 }, { "firstbit_lo", FBLO, 1, 1, 'i', 0 }, { "firstbit_hi", FBHI, 1, 1, 'i', 0 }, { "firstbit_shi", FBSHI, 1, 1, 'i', 0 }, { "ubfe", UBFE, 3, 1, 'i', 0 }, { "ibfe", IBFE, 3, 1, 'i', 0 }, { "bfi", BFI, 4, 1, 'i', 0 }, { "msad", MSAD, 3, 1, 'i', 0 },
};
static u32 seed = 12345; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
static u32 rand_f(void) { static const float t[] = { 0, -0.0f, 1, -1, 0.5f, 1.5f, 2.5f, -2.5f, 3, 0.1f, 255, -7.75f, 1e10f, -1e10f, 1e30f, 2147483648.0f, 4294967296.0f, -2147483648.0f, INFINITY, -INFINITY, NAN }; u32 r = rnd(); return r % 3 ? fb((float)(i32)(rnd() % 20001 - 10000) / 128) : fb(t[r / 3 % 21]); }
static u32 rand_i(void) { static const u32 t[] = { 0, 1, 2, 31, 32, 33, ~0u, 0x80000000, 0x7fffffff, 255, 65535, 0x7c00, 0x3c00, 0x0001, 0xfc01 }; u32 r = rnd(); return r % 3 == 0 ? t[r / 3 % 15] : r % 3 == 1 ? rnd() % 64 : rnd(); }
static bool near(u32 a, u32 b, int ulp) { if (a == b || (isnan(bf(a)) && isnan(bf(b)))) return true; if (ulp < 0) return fabsf(bf(a) - bf(b)) < 2e-3f || !isfinite(bf(b)); if (!ulp) return bf(a) == 0 && bf(b) == 0 && false; if (fabsf(bf(b)) < 1.2e-38f && fabsf(bf(a)) < 1.2e-38f) return true; return (a ^ b) >> 31 == 0 && llabs((i64)a - (i64)b) <= ulp; }
static void cs_head(Asm *a, u32 temps, u32 gx) { RAWOP(a, DCL_FLAGS | 1 << 11); a->n--; a->w[a->n - 1] = (DCL_FLAGS | 1 << 11 | 1u << 24); (void)temps; (void)gx; }
static void std_decl(Asm *a, u32 temps, u32 gx) { a->n = 0; a->w[a->n++] = DCL_FLAGS | 1 << 11 | 1u << 24; opx(a, DCL_RAW, (Tok[]){ R1(RSRC, 0) }, 1, NULL, 0); opx(a, DCL_UAV_RAW, (Tok[]){ R1(UAV, 0) }, 1, NULL, 0); OP(a, DCL_IN, D0(TID, 7)); RAWOP(a, DCL_TEMPS, temps); RAWOP(a, DCL_GROUP, gx, 1, 1); (void)cs_head; }
#define CASES 256
static void alu_test(int q, int var) { // var 0: thẳng; 1: xoáy, mặt nạ xz; 2: đảo dấu toán hạng đầu, saturate
    int op = alus[q].op, ns = alus[q].nsrc, nd = alus[q].ndst; char kind = alus[q].kind; char name[64]; snprintf(name, sizeof name, "%s_%d", alus[q].name, var); static const u8 sw[4] = { 3, 2, 1, 0 };
    bool fsat = var == 2 && kind != 'i' && op != FTOI && op != FTOU && op != LT && op != GE && op != EQ && op != NE; if (var == 2 && (kind == 'i' || op == MOVC || op == SWAPC)) return;
    Asm a; std_decl(&a, 10, 1); OP(&a, IMAD, D(TEMP, 0, 1), S0(TID, X4), I1(64), I1(0)); int mask = var == 1 ? 5 : 15;
    for (int k = 0; k < ns; k++) { OP(&a, IADD, D(TEMP, 0, 2), S(TEMP, 0, X4), I1((u32)k * 16)); OP(&a, LD_RAW, D(TEMP, 1 + k, 15), S(TEMP, 0, Y4), S(RSRC, 0, XYZW)); }
    OP(&a, MOV, D(TEMP, 6, 15), I4(7, 7, 7, 7)); OP(&a, MOV, D(TEMP, 7, 15), I4(7, 7, 7, 7));
    Tok t[8]; int n = 0; t[n++] = D(TEMP, 6, mask); if (nd == 2) t[n++] = D(TEMP, 7, mask);
    for (int k = 0; k < ns; k++) { t[n] = S(TEMP, 1 + k, var == 1 ? 0x1b : XYZW); if (var == 2 && !k) t[n] = mod(t[n], 1); n++; }
    opx(&a, (u32)op | (fsat ? SAT : 0), t, n, NULL, 0); OP(&a, ISHL, D(TEMP, 0, 1), S0(TID, X4), I1(5)); OP(&a, STORE_RAW, D(UAV, 0, 15), S(TEMP, 0, X4), S(TEMP, 6, XYZW)); OP(&a, IADD, D(TEMP, 0, 1), S(TEMP, 0, X4), I1(16)); OP(&a, STORE_RAW, D(UAV, 0, 15), S(TEMP, 0, X4), S(TEMP, 7, XYZW)); OP0(&a, RET);
    make(5, 0x50, &a, NULL, 0, NULL, 0, NULL, 0); Shader s; if (!xlate(&s, name)) { shader_free(&s); return; }
    if (have_vk) {
        for (u32 k = 0; k < CASES * 16; k++) bin.p[k] = kind == 'i' ? rand_i() : kind == 'f' ? rand_f() : rnd() & 1 ? rand_i() : rand_f();
        CHECK(run_cs(&s, CASES), "%s: không chạy được", name); int wrong = 0;
        for (u32 k = 0; k < CASES && !wrong; k++) for (int c = 0; c < 4; c++) {
            u32 in[4], e1 = 7, e0 = 7; for (int j = 0; j < 4; j++) in[j] = bin.p[k * 16 + (u32)j * 4 + (var == 1 ? sw[c] : (u32)c)];
            if (var == 2) in[0] ^= 1u << 31;
            if (mask >> c & 1) { e0 = ref(op, in, &e1); if (fsat) { e0 = fb(fminf(1, fmaxf(0, bf(e0)))); if (nd == 2) e1 = fb(fminf(1, fmaxf(0, bf(e1)))); } }
            u32 g0 = bout.p[k * 8 + (u32)c], g1 = bout.p[k * 8 + 4 + (u32)c]; bool ff = kind == 'f' && op != FTOI && op != FTOU; int ulp = alus[q].ulp; if (op == SINCOS && !(fabsf(bf(in[0])) < 100)) continue;
            bool z = (ff || kind == 'f') && bf(g0) == 0 && bf(e0) == 0 && (op == MIN_ || op == MAX_ || op == FRC || op == RPI || op == RZ || op == RNE || fsat); // dấu của số 0 ở đây không bắt buộc
            if (!(z || near(g0, e0, ulp) || (isnan(bf(g0)) && isnan(bf(e0)) && (kind != 'i' && ff))) || (nd == 2 && !near(g1, e1, ulp) && !(fsat && bf(g1) == 0 && bf(e1) == 0))) { printf("  %s ca %u.%d: vào %08x %08x %08x %08x (%g %g %g), ra %08x %08x, cần %08x %08x\n", name, k, c, in[0], in[1], in[2], in[3], bf(in[0]), bf(in[1]), bf(in[2]), g0, g1, e0, e1); wrong = 1; break; }
        }
        CHECK(!wrong, "%s: kết quả sai", name);
    }
    shader_free(&s);
}

// ---- luồng điều khiển, bộ nhớ, ảnh ----
static Shader sh_cs; static u32 cs_groups = 16;
static bool cs_go(Asm *a, u32 ver, const char *name) { // dịch, kiểm, chạy
    make(5, ver, a, NULL, 0, NULL, 0, NULL, 0); if (!xlate(&sh_cs, name)) { shader_free(&sh_cs); return false; }
    if (!have_vk) { shader_free(&sh_cs); return false; }
    memset(bout.p, 0xcd, 16384); bool r = run_cs(&sh_cs, cs_groups); CHECK(r, "%s: không chạy được", name); shader_free(&sh_cs); return r;
}
static void out4(Asm *a, u32 at, Tok v) { OP(a, IMAD, D(TEMP, 9, 1), S0(TID, X4), I1(64), I1(at * 16)); OP(a, STORE_RAW, D(UAV, 0, 15), S(TEMP, 9, X4), v); } // 4 vec4 cho mỗi luồng
#define OUTU(id, slot, c) bout.p[(id) * 16 + (slot) * 4 + (c)]
static void flow_test(void) {
    Asm a; std_decl(&a, 10, 1); // vòng lặp, break, continue, if lồng: tổng các số lẻ dưới id, dừng khi quá 50
    OP(&a, MOV, D(TEMP, 0, 15), I4(0, 0, 0, 0)); OP0(&a, LOOP); OP(&a, UGE, D(TEMP, 1, 1), S(TEMP, 0, X4), S0(TID, X4)); OP(&a, BREAKC | NZ, S(TEMP, 1, X4)); OP(&a, IADD, D(TEMP, 0, 1), S(TEMP, 0, X4), I1(1)); OP(&a, AND, D(TEMP, 1, 1), S(TEMP, 0, X4), I1(1)); OP(&a, CONTINUEC, S(TEMP, 1, X4));
    OP(&a, IADD, D(TEMP, 0, 2), S(TEMP, 0, Y4), S(TEMP, 0, X4)); OP(&a, ULT, D(TEMP, 1, 1), I1(50), S(TEMP, 0, Y4)); OP(&a, IF | NZ, S(TEMP, 1, X4)); OP(&a, MOV, D(TEMP, 0, 4), I1(99)); OP0(&a, BREAK); OP(&a, MOV, D(TEMP, 0, 4), I1(1)); OP0(&a, ELSE); OP(&a, IADD, D(TEMP, 0, 8), S(TEMP, 0, W4), I1(1)); OP0(&a, ENDIF); OP0(&a, ENDLOOP); out4(&a, 0, S(TEMP, 0, XYZW));
    // switch có rơi xuống, default giữa chừng, lồng trong vòng lặp có continue
    OP(&a, AND, D(TEMP, 2, 1), S0(TID, X4), I1(7)); OP(&a, MOV, D(TEMP, 3, 15), I4(0, 0, 0, 0)); OP(&a, SWITCH, S(TEMP, 2, X4)); OP(&a, CASE, I1(0)); OP(&a, MOV, D(TEMP, 3, 1), I1(10)); OP0(&a, BREAK); OP(&a, CASE, I1(1)); OP(&a, CASE, I1(2)); OP(&a, MOV, D(TEMP, 3, 1), I1(20)); OP0(&a, BREAK);
    OP(&a, CASE, I1(3)); OP(&a, IF | NZ, S(TEMP, 2, X4)); OP(&a, MOV, D(TEMP, 3, 1), I1(30)); OP0(&a, BREAK); OP0(&a, ENDIF); OP(&a, MOV, D(TEMP, 3, 1), I1(31)); OP0(&a, BREAK); OP0(&a, DEFAULT); OP(&a, MOV, D(TEMP, 3, 1), I1(40)); OP0(&a, BREAK); OP(&a, CASE, I1(6)); OP(&a, MOV, D(TEMP, 3, 1), I1(60)); OP0(&a, BREAK); OP0(&a, ENDSWITCH);
    OP(&a, MOV, D(TEMP, 4, 1), I1(0)); OP0(&a, LOOP); OP(&a, IADD, D(TEMP, 4, 1), S(TEMP, 4, X4), I1(1)); OP(&a, UGE, D(TEMP, 1, 1), S(TEMP, 4, X4), I1(6)); OP(&a, BREAKC | NZ, S(TEMP, 1, X4)); OP(&a, SWITCH, S(TEMP, 4, X4)); OP(&a, CASE, I1(2)); OP0(&a, CONTINUE); OP(&a, CASE, I1(4)); OP(&a, IADD, D(TEMP, 3, 4), S(TEMP, 3, Z4), I1(100)); OP0(&a, BREAK); OP0(&a, ENDSWITCH); OP(&a, IADD, D(TEMP, 3, 2), S(TEMP, 3, Y4), I1(1)); OP0(&a, ENDLOOP);
    out4(&a, 1, S(TEMP, 3, XYZW)); OP(&a, ULT, D(TEMP, 1, 1), S0(TID, X4), I1(5)); OP(&a, RETC | NZ, S(TEMP, 1, X4)); out4(&a, 2, I4(1, 2, 3, 4)); OP0(&a, RET);
    if (cs_go(&a, 0x50, "luong")) for (u32 id = 0; id < 16; id++) {
        u32 x = 0, y = 0, z = 0, w = 0; for (;;) { if (x >= id) break; x++; if (!(x & 1)) continue; y += x; if (y > 50) { z = 99; break; } w++; } // continuec_z: bỏ số chẵn
        CHECK(OUTU(id, 0, 0) == x && OUTU(id, 0, 1) == y && OUTU(id, 0, 2) == z && OUTU(id, 0, 3) == w, "vòng lặp id %u: %u %u %u %u, cần %u %u %u %u", id, OUTU(id, 0, 0), OUTU(id, 0, 1), OUTU(id, 0, 2), OUTU(id, 0, 3), x, y, z, w);
        static const u32 sw[8] = { 10, 20, 20, 30, 40, 40, 60, 40 }; CHECK(OUTU(id, 1, 0) == sw[id & 7] && OUTU(id, 1, 1) == 4 && OUTU(id, 1, 2) == 100, "switch id %u: %u %u %u", id, OUTU(id, 1, 0), OUTU(id, 1, 1), OUTU(id, 1, 2)); CHECK(OUTU(id, 2, 0) == (id < 5 ? 0xcdcdcdcd : 1), "retc id %u", id);
    }
    a.n = 0; std_decl(&a, 10, 1); a.w[a.n++] = CUSTOM | 3 << 11; a.w[a.n++] = 2 + 16; for (u32 k = 0; k < 16; k++) a.w[a.n++] = 1000 + k; // icb, x#, cb động, call
    opx(&a, DCL_CB | 1 << 11, (Tok[]){ S2(CB, 0, 32, XYZW) }, 1, NULL, 0); RAWOP(&a, DCL_XTEMP, 0, 8, 4); OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(7)); OP(&a, MOV, D(TEMP, 0, 2), I1(0)); OP0(&a, LOOP); OP(&a, UGE, D(TEMP, 1, 1), S(TEMP, 0, Y4), I1(8)); OP(&a, BREAKC | NZ, S(TEMP, 1, X4)); OP(&a, IMUL, null_(), D(TEMP, 1, 15), S(TEMP, 0, Y4), I4(1, 10, 100, 1000)); OP(&a, MOV, D2r(XTEMP, 0, 0, 15, 0, 1), S(TEMP, 1, XYZW)); OP(&a, IADD, D(TEMP, 0, 2), S(TEMP, 0, Y4), I1(1)); OP0(&a, ENDLOOP);
    OP(&a, MOV, D2(XTEMP, 0, 7, 2), I1(5)); out4(&a, 0, S2r(XTEMP, 0, 0, XYZW, 0, 0)); out4(&a, 1, S1r(ICB, 0, XYZW, 0, 0)); out4(&a, 2, S2r(CB, 0, 1, 0x1b, 0, 0)); OP(&a, CALLC | NZ, S(TEMP, 0, X4), R1(LABEL, 3)); out4(&a, 3, S(TEMP, 5, XYZW)); OP0(&a, RET); OP(&a, LABEL_, R1(LABEL, 3)); OP(&a, MOV, D(TEMP, 5, 15), I4(9, 8, 7, 6)); OP0(&a, RET);
    for (u32 k = 0; k < 4096 && have_vk; k++) bcb.p[k] = 5000 + k;
    if (cs_go(&a, 0x50, "chi_so")) for (u32 id = 0; id < 16; id++) { u32 q = id & 7; for (u32 c = 0; c < 4; c++) { static const u32 m[4] = { 1, 10, 100, 1000 }; CHECK(OUTU(id, 0, c) == (q == 7 && c == 1 ? 5 : q * m[c]), "x# id %u.%u = %u", id, c, OUTU(id, 0, c)); CHECK(OUTU(id, 1, c) == (q < 4 ? 1000 + q * 4 + c : 0), "icb id %u.%u = %u", id, c, OUTU(id, 1, c)); CHECK(OUTU(id, 2, c) == 5000 + (q + 1) * 4 + 3 - c, "cb id %u.%u = %u", id, c, OUTU(id, 2, c)); CHECK(OUTU(id, 3, c) == (q ? 9 - c : 0), "call id %u.%u = %u", id, c, OUTU(id, 3, c)); } }
}
static void mem_test(void) {
    if (have_vk) { for (u32 k = 0; k < 1024; k++) bin.p[k] = k * 3; memset(bstr.p, 0, 4096); memset(bcnt.p, 0, 256); for (u32 k = 0; k < 64; k++) { ((float *)btyp.p)[k] = (float)k * 0.5f; butyp.p[k] = k; } }
    Asm a; std_decl(&a, 10, 4); a.w[a.n - 3] = 4; // nhóm 4 luồng: tgsm, atomic, bộ đếm, structured, typed
    opx(&a, DCL_STR, (Tok[]){ R1(RSRC, 1) }, 1, (u32[]){ 16 }, 1); opx(&a, DCL_UAV_STR | 1 << 23, (Tok[]){ R1(UAV, 1) }, 1, (u32[]){ 8 }, 1); opx(&a, DCL_RES | 1 << 11, (Tok[]){ R1(RSRC, 2) }, 1, (u32[]){ 0x5555 }, 1); opx(&a, DCL_UAV_TYPED | 1 << 11, (Tok[]){ R1(UAV, 2) }, 1, (u32[]){ 0x4444 }, 1);
    opx(&a, DCL_TGSM_RAW, (Tok[]){ R1(TGSM, 0) }, 1, (u32[]){ 64 }, 1); opx(&a, DCL_TGSM_STR, (Tok[]){ R1(TGSM, 1) }, 1, (u32[]){ 8, 4 }, 2);
    OP(&a, STORE_RAW, D(TGSM, 0, 1), I1(0), I1(0)); OP0(&a, SYNC | 3 << 11); OP(&a, A_IADD, R1(TGSM, 0), I1(0), S0(TID, X4)); OP(&a, STORE_STR, D(TGSM, 1, 3), S0(TIDG, X4), I1(0), S0(TID, X4)); OP0(&a, SYNC | 3 << 11); OP(&a, LD_RAW, D(TEMP, 0, 1), I1(0), S(TGSM, 0, X4));
    OP(&a, XOR, D(TEMP, 1, 1), S0(TIDG, X4), I1(3)); OP(&a, LD_STR, D(TEMP, 0, 2), S(TEMP, 1, X4), I1(4), S(TGSM, 1, X4)); OP(&a, MOV, D(TEMP, 0, 4), S0(TIDX, X4)); OP(&a, MOV, D(TEMP, 0, 8), S0(GID, X4)); out4(&a, 0, S(TEMP, 0, XYZW));
    OP(&a, ALLOC, D(TEMP, 2, 1), R1(UAV, 1)); OP(&a, STORE_STR, D(UAV, 1, 3), S(TEMP, 2, X4), I1(0), S(TEMP, 2, X4)); OP(&a, LD_STR, D(TEMP, 2, 14), S0(TID, X4), I1(4), S(RSRC, 1, 0x90)); out4(&a, 1, S(TEMP, 2, XYZW));
    OP(&a, LD, D(TEMP, 3, 15), S0(TID, X4), S(RSRC, 2, 0x1b)); out4(&a, 2, S(TEMP, 3, XYZW));
    OP(&a, I_UMAX, D(TEMP, 4, 1), R1(UAV, 2), S0(TID, X4), I1(8)); OP(&a, I_CMP, D(TEMP, 4, 2), R1(UAV, 2), S0(TID, X4), I1(9), I1(77)); OP(&a, LD_UAV, D(TEMP, 4, 4), S0(TID, X4), S(UAV, 2, X4)); OP(&a, BUFINFO, D(TEMP, 4, 8), S(RSRC, 1, X4)); out4(&a, 3, S(TEMP, 4, XYZW)); OP0(&a, RET);
    cs_groups = 4; if (cs_go(&a, 0x50, "bo_nho")) {
        u32 seen = 0; for (u32 id = 0; id < 16; id++) {
            u32 g = id / 4; CHECK(OUTU(id, 0, 0) == g * 16 + 6 && OUTU(id, 0, 1) == g * 4 + (id % 4 ^ 3) && OUTU(id, 0, 2) == id % 4 && OUTU(id, 0, 3) == g, "tgsm id %u: %u %u %u %u", id, OUTU(id, 0, 0), OUTU(id, 0, 1), OUTU(id, 0, 2), OUTU(id, 0, 3));
            seen |= 1u << OUTU(id, 1, 0); CHECK(OUTU(id, 1, 1) == (id * 4 + 1) * 3 && OUTU(id, 1, 2) == (id * 4 + 2) * 3 && OUTU(id, 1, 3) == (id * 4 + 3) * 3, "structured id %u: %u %u %u", id, OUTU(id, 1, 1), OUTU(id, 1, 2), OUTU(id, 1, 3)); CHECK(bstr.p[id * 2] == id && bstr.p[id * 2 + 1] == id, "append %u", id);
            for (u32 c = 0; c < 4; c++) CHECK(OUTU(id, 2, c) == fb((float)(id * 4 + 3 - c) * 0.5f), "typed id %u.%u", id, c);
            u32 m = id > 8 ? id : 8; CHECK(OUTU(id, 3, 0) == id && OUTU(id, 3, 1) == m && OUTU(id, 3, 2) == (m == 9 ? 77 : m) && OUTU(id, 3, 3) == 65536 / 16, "atomic id %u: %u %u %u %u", id, OUTU(id, 3, 0), OUTU(id, 3, 1), OUTU(id, 3, 2), OUTU(id, 3, 3));
        }
        CHECK(seen == 0xffff && bcnt.p[0] == 16, "bộ đếm: %x %u", seen, bcnt.p[0]);
    }
    cs_groups = 16;
}
static double bd(const u32 *p) { double d; memcpy(&d, p, 8); return d; }
static void dbl_test(void) {
    static const double A[8] = { 1.5, -2.25, 1e100, 3, 0.1, 7, -1, 1e-5 }, B[8] = { 2, 0.5, 1e99, 3, 0.3, -7, 4, 1e5 }; if (have_vk) for (int k = 0; k < 8; k++) { memcpy(bin.p + k * 8, &A[k], 8); memcpy(bin.p + k * 8 + 2, &B[k], 8); }
    Asm a; std_decl(&a, 10, 1); OP(&a, ISHL, D(TEMP, 0, 1), S0(TID, X4), I1(5)); OP(&a, LD_RAW, D(TEMP, 1, 15), S(TEMP, 0, X4), S(RSRC, 0, XYZW)); OP(&a, DADD, D(TEMP, 2, 3), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); OP(&a, DMUL, D(TEMP, 2, 12), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); out4(&a, 0, S(TEMP, 2, XYZW));
    OP(&a, DLT, D(TEMP, 3, 1), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); OP(&a, DTOF, D(TEMP, 3, 2), S(TEMP, 1, 0xee)); OP(&a, DTOI, D(TEMP, 3, 4), S(TEMP, 1, 0x44)); OP(&a, DEQ, D(TEMP, 3, 8), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); out4(&a, 1, S(TEMP, 3, XYZW));
    OP(&a, DDIV, D(TEMP, 2, 3), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); OP(&a, DMAX, D(TEMP, 2, 12), S(TEMP, 1, 0x44), mod(S(TEMP, 1, 0xee), 1)); out4(&a, 2, S(TEMP, 2, XYZW)); OP(&a, ITOD, D(TEMP, 2, 3), S0(TID, X4)); OP(&a, FTOD, D(TEMP, 2, 12), F4(0.5f, 0.25f, 0, 0)); out4(&a, 3, S(TEMP, 2, XYZW)); OP0(&a, RET);
    cs_groups = 8; if (cs_go(&a, 0x50, "double")) for (u32 k = 0; k < 8; k++) {
        CHECK(bd(&OUTU(k, 0, 0)) == A[k] + B[k] && bd(&OUTU(k, 0, 2)) == A[k] * B[k], "dadd dmul %u: %g %g", k, bd(&OUTU(k, 0, 0)), bd(&OUTU(k, 0, 2))); i32 q = A[k] > 2e9 ? 0x7fffffff : (i32)A[k];
        CHECK(OUTU(k, 1, 0) == M(A[k] < B[k]) && OUTU(k, 1, 1) == fb((float)B[k]) && OUTU(k, 1, 2) == (u32)q && OUTU(k, 1, 3) == M(A[k] == B[k]), "dlt dtof dtoi deq %u: %x %g %d %x", k, OUTU(k, 1, 0), bf(OUTU(k, 1, 1)), (i32)OUTU(k, 1, 2), OUTU(k, 1, 3));
        CHECK(fabs(bd(&OUTU(k, 2, 0)) / (A[k] / B[k]) - 1) < 1e-14 && bd(&OUTU(k, 2, 2)) == fmax(A[k], -B[k]), "ddiv dmax %u", k); CHECK(bd(&OUTU(k, 3, 0)) == k && bd(&OUTU(k, 3, 2)) == 0.25, "itod ftod %u: %g %g", k, bd(&OUTU(k, 3, 0)), bd(&OUTU(k, 3, 2)));
    }
    cs_groups = 16;
}
static void sampler_dcl(Asm *a, int reg, u32 mode) { opx(a, DCL_SAMPLER | mode << 11, (Tok[]){ R1(SAMP, reg) }, 1, NULL, 0); }
static void tex_test(void) {
    Asm a; std_decl(&a, 10, 1); sampler_dcl(&a, 0, 0); sampler_dcl(&a, 1, 1); opx(&a, DCL_RES | 3 << 11, (Tok[]){ R1(RSRC, 1) }, 1, (u32[]){ 0x5555 }, 1); opx(&a, DCL_RES | 8 << 11, (Tok[]){ R1(RSRC, 2) }, 1, (u32[]){ 0x5555 }, 1); opx(&a, DCL_UAV_TYPED | 3 << 11, (Tok[]){ R1(UAV, 1) }, 1, (u32[]){ 0x4444 }, 1);
    OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(3)); OP(&a, USHR, D(TEMP, 0, 2), S0(TID, X4), I1(2)); OP(&a, MOV, D(TEMP, 0, 12), I4(0, 0, 0, 0)); OP(&a, LD, D(TEMP, 1, 15), S(TEMP, 0, XYZW), S(RSRC, 1, 0xe1)); out4(&a, 0, S(TEMP, 1, XYZW)); // yxzw
    OP(&a, UTOF, D(TEMP, 2, 3), S(TEMP, 0, XYZW)); OP(&a, MAD, D(TEMP, 2, 3), S(TEMP, 2, XYZW), F4(0.25f, 0.25f, 0, 0), F4(0.25f, 0.25f, 0, 0)); OP(&a, SAMPLE_L, D(TEMP, 1, 15), S(TEMP, 2, XYZW), S(RSRC, 1, XYZW), R1(SAMP, 0), I1(fb(0))); out4(&a, 1, S(TEMP, 1, XYZW)); // giữa 4 texel
    OP(&a, GATHER4, D(TEMP, 1, 15), S(TEMP, 2, XYZW), S(RSRC, 1, XYZW), (Tok){ { 2u | 2 << 2 | 1 << 4 | SAMP << 12 | 1u << 20, 0 }, 2 }); out4(&a, 2, S(TEMP, 1, XYZW));
    OP(&a, STORE_UAV, D(UAV, 1, 15), S(TEMP, 0, XYZW), S0(TID, X4)); OP(&a, MOV, D(TEMP, 3, 1), I1(1)); OP(&a, RESINFO | 2 << 11, D(TEMP, 1, 11), S(TEMP, 3, X4), S(RSRC, 1, XYZW)); OP(&a, RESINFO | 2 << 11, D(TEMP, 1, 4), I1(0), S(RSRC, 2, XYZW)); out4(&a, 3, S(TEMP, 1, XYZW)); OP0(&a, RET);
    if (cs_go(&a, 0x50, "anh")) for (u32 id = 0; id < 16; id++) {
        int x = (int)id & 3, y = (int)id >> 2; CHECK(bf(OUTU(id, 0, 0)) == texel(0, 0, x, y, 1) && bf(OUTU(id, 0, 1)) == texel(0, 0, x, y, 0) && bf(OUTU(id, 0, 3)) == texel(0, 0, x, y, 3), "ld id %u: %g %g", id, bf(OUTU(id, 0, 0)), bf(OUTU(id, 0, 1)));
        int x1 = (x + 1) & 3, y1 = (y + 1) & 3; float e = (texel(0, 0, x, y, 2) + texel(0, 0, x1, y, 2) + texel(0, 0, x, y1, 2) + texel(0, 0, x1, y1, 2)) / 4; CHECK(fabsf(bf(OUTU(id, 1, 2)) - e) < 0.2f, "sample_l id %u: %g cần %g", id, bf(OUTU(id, 1, 2)), e);
        CHECK(bf(OUTU(id, 2, 3)) == texel(0, 0, x, y, 1) && bf(OUTU(id, 2, 0)) == texel(0, 0, x, y1, 1) && bf(OUTU(id, 2, 1)) == texel(0, 0, x1, y1, 1), "gather4 id %u: %g %g", id, bf(OUTU(id, 2, 3)), bf(OUTU(id, 2, 0)));
        CHECK(OUTU(id, 3, 0) == 2 && OUTU(id, 3, 1) == 2 && OUTU(id, 3, 3) == 3 && OUTU(id, 3, 2) == 3, "resinfo id %u: %u %u %u %u", id, OUTU(id, 3, 0), OUTU(id, 3, 1), OUTU(id, 3, 2), OUTU(id, 3, 3));
    }
    std_decl(&a, 10, 1); sampler_dcl(&a, 0, 0); sampler_dcl(&a, 1, 1); opx(&a, DCL_RES | 3 << 11, (Tok[]){ R1(RSRC, 1) }, 1, (u32[]){ 0x5555 }, 1); opx(&a, DCL_RES | 8 << 11, (Tok[]){ R1(RSRC, 2) }, 1, (u32[]){ 0x5555 }, 1); opx(&a, DCL_UAV_TYPED | 3 << 11, (Tok[]){ R1(UAV, 1) }, 1, (u32[]){ 0x4444 }, 1);
    OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(3)); OP(&a, USHR, D(TEMP, 0, 2), S0(TID, X4), I1(2)); OP(&a, MOV, D(TEMP, 0, 12), I4(0, 0, 0, 0)); a.w[a.n] = 0; int at = a.n; OP(&a, LD | 1u << 31, D(TEMP, 1, 15), S(TEMP, 0, XYZW), S(RSRC, 1, XYZW)); memmove(a.w + at + 2, a.w + at + 1, (size_t)(a.n - at - 1) * 4); a.w[at + 1] = 1 | 0xf << 9 | 1 << 13; a.n++; a.w[at] += 1u << 24; // aoffimmi(-1, 1)
    out4(&a, 0, S(TEMP, 1, XYZW)); OP(&a, UTOF, D(TEMP, 2, 7), S(TEMP, 0, 0x94)); OP(&a, MAD, D(TEMP, 2, 7), S(TEMP, 2, XYZW), F4(0.25f, 0.25f, 0, 0), F4(0.125f, 0.125f, 1, 0)); OP(&a, SAMPLE_D, D(TEMP, 1, 15), S(TEMP, 2, XYZW), S(RSRC, 2, XYZW), R1(SAMP, 0), F4(0, 0, 0, 0), F4(0, 0, 0, 0)); out4(&a, 1, S(TEMP, 1, XYZW));
    OP(&a, LD_UAV, D(TEMP, 1, 3), S(TEMP, 0, XYZW), S(UAV, 1, X4)); OP(&a, I_OR, D(TEMP, 1, 4), R1(UAV, 1), S(TEMP, 0, XYZW), I1(64)); OP(&a, LD_UAV, D(TEMP, 1, 8), S(TEMP, 0, XYZW), S(UAV, 1, X4)); out4(&a, 2, S(TEMP, 1, XYZW));
    OP(&a, GATHER4_PO, D(TEMP, 1, 15), S(TEMP, 2, XYZW), I4(1, 0, 0, 0), S(RSRC, 1, XYZW), (Tok){ { 2u | 2 << 2 | 0 << 4 | SAMP << 12 | 1u << 20, 0 }, 2 }); out4(&a, 3, S(TEMP, 1, XYZW)); OP0(&a, RET);
    if (cs_go(&a, 0x50, "anh2")) for (u32 id = 0; id < 16; id++) {
        int x = (int)id & 3, y = (int)id >> 2; if (x > 0 && y < 3) CHECK(bf(OUTU(id, 0, 0)) == texel(0, 0, x - 1, y + 1, 0), "ld có độ dời id %u: %g", id, bf(OUTU(id, 0, 0)));
        CHECK(fabsf(bf(OUTU(id, 1, 0)) - texel(0, 1, x, y, 0)) < 0.2f, "sample_d mảng id %u: %g cần %g", id, bf(OUTU(id, 1, 0)), texel(0, 1, x, y, 0)); CHECK(OUTU(id, 2, 0) == id && OUTU(id, 2, 2) == id && OUTU(id, 2, 3) == (id | 64), "UAV ảnh id %u: %u %u %u", id, OUTU(id, 2, 0), OUTU(id, 2, 2), OUTU(id, 2, 3));
    }
}
static Tok R3(int type, u32 id, u32 lo, u32 hi) { return (Tok){ { (u32)type << 12 | 3u << 20, id, lo, hi }, 4 }; }
static bool loc_push(void *w, int st, const ShRes *r, ShLoc *l) { // cb0 trong push constant, cb1 và t0 qua địa chỉ GPU, t1 trong bảng có gốc ở push constant
    if (r->cls == RES_CBV) { *l = r->reg ? (ShLoc){ LOC_ADDR, 0, 0, 0, 32, false } : (ShLoc){ LOC_PUSH, 0, 0, 0, 0, false }; return true; }
    if (r->cls == RES_SRV && !r->reg) { *l = (ShLoc){ LOC_ADDR, 0, 0, 0, 40, false }; return true; }
    if (r->cls == RES_SRV) { *l = (ShLoc){ LOC_SET, 0, 16 + r->reg, 1, 0x80000000u | 48, true }; return true; }
    return loc_plain(w, st, r, l);
}
static void sm51_test(void) {
    if (have_vk) for (u32 k = 0; k < 1024; k++) bin.p[k] = k;
    Asm a; a.n = 0; a.w[a.n++] = DCL_FLAGS | 1 << 11 | 1u << 24; opx(&a, DCL_STR, (Tok[]){ R3(RSRC, 0, 0, 3) }, 1, (u32[]){ 16, 0 }, 2); opx(&a, DCL_UAV_RAW, (Tok[]){ R3(UAV, 0, 0, 0) }, 1, (u32[]){ 0 }, 1); OP(&a, DCL_IN, D0(TID, 7)); RAWOP(&a, DCL_TEMPS, 10); RAWOP(&a, DCL_GROUP, 1, 1, 1); // StructuredBuffer t[4]
    OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(3)); Tok t = S2r(RSRC, 0, 0, XYZW, 0, 0); t.w[0] |= 1u << 31; memmove(t.w + 2, t.w + 1, 16); t.w[1] = 1 | 1u << 17; t.n++; OP(&a, LD_STR, D(TEMP, 1, 15), I1(2), I1(0), t);
    OP(&a, IMAD, D(TEMP, 9, 1), S0(TID, X4), I1(64), I1(0)); OP(&a, STORE_RAW, D2(UAV, 0, 0, 15), S(TEMP, 9, X4), S(TEMP, 1, XYZW)); OP0(&a, RET);
    if (cs_go(&a, 0x51, "mang51")) for (u32 id = 0; id < 16; id++) CHECK(OUTU(id, 0, 0) == (id & 3) * 64 + 8 && OUTU(id, 0, 3) == (id & 3) * 64 + 11, "mảng tài nguyên id %u: %u", id, OUTU(id, 0, 0));
    std_decl(&a, 10, 1); opx(&a, DCL_CB | 1 << 11, (Tok[]){ S2(CB, 0, 2, XYZW) }, 1, NULL, 0); opx(&a, DCL_CB | 1 << 11, (Tok[]){ S2(CB, 1, 16, XYZW) }, 1, NULL, 0); opx(&a, DCL_STR, (Tok[]){ R1(RSRC, 1) }, 1, (u32[]){ 16 }, 1); OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(1)); out4(&a, 0, S2r(CB, 0, 0, XYZW, 0, 0)); out4(&a, 1, S2r(CB, 1, 1, XYZW, 0, 0)); OP(&a, LD_RAW, D(TEMP, 1, 15), I1(32), S(RSRC, 0, XYZW)); out4(&a, 2, S(TEMP, 1, XYZW)); OP(&a, LD_STR, D(TEMP, 1, 15), I1(1), I1(0), S(RSRC, 1, XYZW)); out4(&a, 3, S(TEMP, 1, XYZW)); OP0(&a, RET);
    if (opts.spec[2]) off_inner = loc_push; else opts.locate = loc_push;
    opts.push_size = 52; push_n = 13; for (u32 k = 0; k < 8; k++) push[k] = 300 + k;
    if (have_vk) { memcpy(push + 8, &bcb.addr, 8); memcpy(push + 10, &bin.addr, 8); }
    push[12] = 2;
    if (cs_go(&a, 0x50, "push")) for (u32 id = 0; id < 16; id++) { u32 q = id & 1; CHECK(OUTU(id, 0, 1) == 301 + q * 4, "cb push id %u: %u", id, OUTU(id, 0, 1)); CHECK(OUTU(id, 1, 2) == bcb.p[(q + 1) * 4 + 2], "cb địa chỉ id %u: %u", id, OUTU(id, 1, 2)); CHECK(OUTU(id, 2, 0) == 8, "srv địa chỉ id %u: %u", id, OUTU(id, 2, 0)); CHECK(OUTU(id, 3, 0) == 3 * 64 + 4, "bảng có gốc id %u: %u", id, OUTU(id, 3, 0)); }
    if (opts.spec[2]) off_inner = loc_plain; else opts.locate = loc_plain;
    opts.push_size = 0; push_n = 0;
}

static void off_test(void) { // chạy lại các bài về bộ nhớ với mọi buffer bắt đầu ở chỗ không tròn lề: kết quả phải y hệt
    VBuf *v[] = { &bin, &bout, &bstr, &bcnt, &btyp, &butyp }; static const u32 d[] = { 20, 44, 8, 12, 32, 12 }; for (int k = 0; k < 6; k++) if (have_vk) { v[k]->delta = d[k]; v[k]->p += d[k] / 4; v[k]->addr += d[k]; }
    off_inner = loc_plain; opts.locate = loc_off; opts.spec[2] = 3; flow_test(); mem_test(); dbl_test(); sm51_test();
    opts.locate = loc_plain; opts.spec[2] = 0; for (int k = 0; k < 6; k++) if (have_vk) { v[k]->p -= d[k] / 4; v[k]->addr -= d[k]; v[k]->delta = 0; }
}

// ---- vẽ thật: VS, HS, DS, GS, PS, stream output ----
#define RTW 16
static VkImage rt[2]; static VkImageView rtv[2]; static VBuf vbuf, sobuf, pix[2];
static bool draw(Shader **s, int n, VkPrimitiveTopology topo, u32 patch, const VkVertexInputAttributeDescription *at, int nat, u32 stride, u32 verts, u32 inst, u32 first, bool so) {
    if (!have_vk) return false;
    if (!rt[0]) { rt[0] = mkimg(RTW, RTW, 1, 1, VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_VIEW_TYPE_2D, &rtv[0]); rt[1] = mkimg(RTW, RTW, 1, 1, VK_FORMAT_R32G32B32A32_UINT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_VIEW_TYPE_2D, &rtv[1]); pix[0] = mkbuf(RTW * RTW * 16, 0, false); pix[1] = mkbuf(RTW * RTW * 16, 0, false); }
    Bind b = bind_res(s, n); VkPipelineShaderStageCreateInfo st[5]; static const VkShaderStageFlagBits bit[] = { 1, 2, 4, 8, 16 }; bool ps = false; for (int k = 0; k < n; k++) { st[k] = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, bit[s[k]->stage], module(s[k]), "main", NULL }; ps |= s[k]->stage == SH_PS; }
    VkVertexInputBindingDescription vb = { 0, stride, 0 }; VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, NULL, 0, nat ? 1 : 0, &vb, (u32)nat, at }; VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = topo }; VkPipelineTessellationStateCreateInfo te = { .sType = VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, .patchControlPoints = patch };
    VkViewport vp = { 0, RTW, RTW, -(float)RTW, 0, 1 }; VkRect2D sc = { { 0, 0 }, { RTW, RTW } }; VkPipelineViewportStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc }; VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1, .frontFace = VK_FRONT_FACE_CLOCKWISE, .rasterizerDiscardEnable = !ps }; VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1 };
    VkPipelineColorBlendAttachmentState ba[2] = { { .colorWriteMask = 15 }, { .colorWriteMask = 15 } }; VkPipelineColorBlendStateCreateInfo bs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 2, .pAttachments = ba }; VkFormat f[2] = { VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_UINT }; VkPipelineRenderingCreateInfo ri = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 2, .pColorAttachmentFormats = f };
    VkGraphicsPipelineCreateInfo gi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = (u32)n, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pTessellationState = patch ? &te : NULL, .pViewportState = &vs, .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &bs, .layout = b.pl }; VkPipeline p = 0; vkCreateGraphicsPipelines(dev, 0, 1, &gi, NULL, &p); if (!p) return false;
    cbegin(); VkRenderingAttachmentInfo ca[2]; for (int k = 0; k < 2; k++) { to_layout(rt[k], 0, 1, 1, 1); ca[k] = (VkRenderingAttachmentInfo){ .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = rtv[k], .imageLayout = 1, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR }; for (int j = 0; j < 4; j++) if (k) ca[k].clearValue.color.uint32[j] = 7; else ca[k].clearValue.color.float32[j] = -9; }
    VkRenderingInfo ren = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = sc, .layerCount = 1, .colorAttachmentCount = 2, .pColorAttachments = ca }; vkCmdBeginRendering(cmd, &ren); vkCmdBindPipeline(cmd, 0, p); vkCmdBindDescriptorSets(cmd, 0, b.pl, 0, 1, &b.set, 0, NULL); VkDeviceSize zero = 0; if (nat) vkCmdBindVertexBuffers(cmd, 0, 1, &vbuf.b, &zero);
    if (so) { VkDeviceSize sz = sobuf.size; vkCmdBindTransformFeedbackBuffersEXT(cmd, 0, 1, &sobuf.b, &zero, &sz); vkCmdBeginTransformFeedbackEXT(cmd, 0, 0, NULL, NULL); }
    vkCmdDraw(cmd, verts, inst, first, 0); if (so) vkCmdEndTransformFeedbackEXT(cmd, 0, 0, NULL, NULL);
    vkCmdEndRendering(cmd); for (int k = 0; k < 2; k++) { to_layout(rt[k], 1, 1, 1, 1); VkBufferImageCopy c = { 0, 0, 0, { 1, 0, 0, 1 }, { 0, 0, 0 }, { RTW, RTW, 1 } }; vkCmdCopyImageToBuffer(cmd, rt[k], 1, pix[k].b, 1, &c); } cend();
    vkDestroyPipeline(dev, p, NULL); for (int k = 0; k < n; k++) vkDestroyShaderModule(dev, st[k].module, NULL); unbind(&b); return true;
}
static float pf(int x, int y, int c) { return ((float *)pix[0].p)[(y * RTW + x) * 4 + c]; } static u32 pu(int x, int y, int c) { return pix[1].p[(y * RTW + x) * 4 + c]; }
static const Sig vs_out[] = { { "SV_Position", 0, 1, 3, 0, 15, 0, 0 }, { "TEXCOORD", 0, 0, 3, 1, 3, 12, 0 }, { "ID", 0, 0, 1, 2, 1, 14, 0 } };
static void mk_vs(Shader *s) { // tam giác phủ màn hình từ VertexID; o1 = tọa độ, o2 = số lượt vẽ và hằng đỉnh
    Asm a; a.n = 0; a.w[a.n++] = DCL_FLAGS | 1 << 11 | 1u << 24; opx(&a, DCL_IN_SGV, (Tok[]){ D(INPUT, 0, 1) }, 1, (u32[]){ 6 }, 1); opx(&a, DCL_IN_SGV, (Tok[]){ D(INPUT, 1, 1) }, 1, (u32[]){ 8 }, 1); OP(&a, DCL_IN, D(INPUT, 2, 3)); OP(&a, DCL_IN, D(INPUT, 3, 1));
    opx(&a, DCL_OUT_SIV, (Tok[]){ D(OUTPUT, 0, 15) }, 1, (u32[]){ 1 }, 1); OP(&a, DCL_OUT, D(OUTPUT, 1, 3)); OP(&a, DCL_OUT, D(OUTPUT, 2, 1)); RAWOP(&a, DCL_TEMPS, 2); OP(&a, ISHL, D(TEMP, 0, 1), S(INPUT, 0, X4), I1(1)); OP(&a, AND, D(TEMP, 0, 1), S(TEMP, 0, X4), I1(2)); OP(&a, AND, D(TEMP, 0, 2), S(INPUT, 0, X4), I1(2)); OP(&a, UTOF, D(TEMP, 0, 3), S(TEMP, 0, XYZW));
    OP(&a, MAD, D(TEMP, 1, 3), S(TEMP, 0, XYZW), F4(2, -2, 0, 0), F4(-1, 1, 0, 0)); OP(&a, MUL, D(OUTPUT, 0, 3), S(TEMP, 1, XYZW), F4(4, 4, 0, 0)); OP(&a, MOV, D(OUTPUT, 0, 12), F4(0, 0, 2, 4)); OP(&a, ADD, D(OUTPUT, 1, 3), S(TEMP, 0, XYZW), S(INPUT, 2, XYZW)); OP(&a, IADD, D(OUTPUT, 2, 1), S(INPUT, 1, X4), S(INPUT, 3, X4)); OP0(&a, RET);
    static const Sig in[] = { { "SV_VertexID", 0, 6, 1, 0, 1, 1, 0 }, { "SV_InstanceID", 0, 8, 1, 1, 1, 1, 0 }, { "OFF", 0, 0, 3, 2, 3, 3, 0 }, { "NUM", 0, 0, 1, 3, 1, 1, 0 } }; make(1, 0x50, &a, in, 4, vs_out, 3, NULL, 0); xlate(s, "vs");
}
static void mk_ps(Shader *s) {
    Asm a; a.n = 0; a.w[a.n++] = DCL_FLAGS | 1 << 11 | 1u << 24; opx(&a, DCL_IN_PS_SIV | 4 << 11, (Tok[]){ D(INPUT, 0, 15) }, 1, (u32[]){ 1 }, 1); OP(&a, DCL_IN_PS | 2 << 11, D(INPUT, 1, 3)); OP(&a, DCL_IN_PS | 1 << 11, D(INPUT, 2, 1)); opx(&a, DCL_IN_PS_SGV | 1 << 11, (Tok[]){ D(INPUT, 2, 2) }, 1, (u32[]){ 9 }, 1);
    OP(&a, DCL_OUT, D(OUTPUT, 0, 15)); OP(&a, DCL_OUT, D(OUTPUT, 1, 15)); RAWOP(&a, DCL_TEMPS, 2); OP(&a, LT, D(TEMP, 0, 1), S(INPUT, 0, X4), I1(fb(1))); OP(&a, DISCARD | NZ, S(TEMP, 0, X4)); OP(&a, MOV, D(OUTPUT, 0, 3), S(INPUT, 1, XYZW)); OP(&a, MOV, D(OUTPUT, 0, 4), S(INPUT, 0, W4)); OP(&a, RTX, D(TEMP, 0, 2), S(INPUT, 1, X4)); OP(&a, MOV, D(OUTPUT, 0, 8), S(TEMP, 0, Y4)); OP(&a, FTOU, D(TEMP, 0, 12), S(INPUT, 0, 0x40)); OP(&a, MOV, D(OUTPUT, 1, 3), S(INPUT, 2, XYZW)); OP(&a, MOV, D(OUTPUT, 1, 12), S(TEMP, 0, XYZW)); OP0(&a, RET);
    static const Sig in[] = { { "SV_Position", 0, 1, 3, 0, 15, 9, 0 }, { "TEXCOORD", 0, 0, 3, 1, 3, 3, 0 }, { "ID", 0, 0, 1, 2, 1, 1, 0 }, { "SV_IsFrontFace", 0, 9, 1, 2, 2, 2, 0 } }, out[] = { { "SV_Target", 0, 64, 3, 0, 15, 0, 0 }, { "SV_Target", 1, 64, 1, 1, 15, 0, 0 } }; make(0, 0x50, &a, in, 4, out, 2, NULL, 0); xlate(s, "ps");
}
static void check_pix(const char *what, u32 id) { int wrong = 0; for (int y = 0; y < RTW && !wrong; y++) for (int x = 0; x < RTW; x++) {
        float u = ((float)x + 0.5f) / RTW, v = ((float)y + 0.5f) / RTW; bool ok = x == 0 ? pf(x, y, 0) == -9 && pu(x, y, 0) == 7 : fabsf(pf(x, y, 0) - u - 10) < 1e-3f && fabsf(pf(x, y, 1) - v - 20) < 1e-3f && fabsf(pf(x, y, 2) - 4) < 1e-3f && fabsf(pf(x, y, 3) - 1.0f / RTW) < 1e-3f && pu(x, y, 0) == id && pu(x, y, 1) == ~0u && (pu(x, y, 2) == (u32)x || pu(x, y, 2) == (u32)y);
        if (!ok) { printf("  %s (%d, %d): %g %g %g %g | %u %x %u %u, cần %g %g 4 id %u\n", what, x, y, pf(x, y, 0), pf(x, y, 1), pf(x, y, 2), pf(x, y, 3), pu(x, y, 0), pu(x, y, 1), pu(x, y, 2), pu(x, y, 3), u + 10, v + 20, id); wrong = 1; break; } } CHECK(!wrong, "%s: hình sai", what); }
static void gfx_test(void) {
    Shader vs, ps, gs, hs, ds, vso; mk_vs(&vs); mk_ps(&ps); if (!vs.code || !ps.code) return;
    VkVertexInputAttributeDescription at[2] = { { 2, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 3, 0, VK_FORMAT_R8_UINT, 8 } }; if (have_vk) { vbuf = mkbuf(4096, 0, false); sobuf = mkbuf(4096, 0, true); for (int k = 0; k < 16; k++) { ((float *)vbuf.p)[k * 3] = 10; ((float *)vbuf.p)[k * 3 + 1] = 20; vbuf.p[k * 3 + 2] = 41; } }
    if (have_vk) { CHECK(draw((Shader *[]){ &vs, &ps }, 2, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, at, 2, 12, 3, 2, 4, false), "không tạo được pipeline vs+ps"); check_pix("vs+ps", 42); }

    Asm a; a.n = 0; a.w[a.n++] = DCL_FLAGS | 1 << 11 | 1u << 24; opx(&a, DCL_IN_SIV, (Tok[]){ D2(INPUT, 3, 0, 15) }, 1, (u32[]){ 1 }, 1); OP(&a, DCL_IN, D2(INPUT, 3, 1, 3)); OP(&a, DCL_IN, D2(INPUT, 3, 2, 1)); OP(&a, DCL_IN, R1(PRIMID, 0)); a.w[a.n - 2] = PRIMID << 12; a.n--; a.w[a.n - 2] -= 1u << 24; // dcl_input vPrim
    RAWOP(&a, DCL_TEMPS, 2); OP0(&a, DCL_PRIM | 3 << 11); OP(&a, DCL_STREAM, R1(STREAM, 0)); OP0(&a, DCL_TOPO | 5 << 11); opx(&a, DCL_OUT_SIV, (Tok[]){ D(OUTPUT, 0, 15) }, 1, (u32[]){ 1 }, 1); OP(&a, DCL_OUT, D(OUTPUT, 1, 3)); OP(&a, DCL_OUT, D(OUTPUT, 2, 1)); opx(&a, DCL_OUT_SIV, (Tok[]){ D(OUTPUT, 3, 1) }, 1, (u32[]){ 4 }, 1); RAWOP(&a, DCL_MAXV, 3);
    OP(&a, MOV, D(TEMP, 0, 1), I1(0)); OP0(&a, LOOP); OP(&a, UGE, D(TEMP, 0, 2), S(TEMP, 0, X4), I1(3)); OP(&a, BREAKC | NZ, S(TEMP, 0, Y4)); { Tok v = { { 2u | 1 << 2 | XYZW << 4 | INPUT << 12 | 2u << 20 | 2u << 22, 2 | 2 << 2 | 1u << 20, 0, 0 }, 4 }; OP(&a, MOV, D(OUTPUT, 0, 15), v); v.w[3] = 1; OP(&a, MOV, D(OUTPUT, 1, 3), v); v.w[3] = 2; OP(&a, IADD, D(OUTPUT, 2, 1), v, I1(100)); } OP(&a, MOV, D(OUTPUT, 3, 1), I1(0)); OP(&a, EMIT_S, R1(STREAM, 0)); OP(&a, IADD, D(TEMP, 0, 1), S(TEMP, 0, X4), I1(1)); OP0(&a, ENDLOOP); OP(&a, CUT_S, R1(STREAM, 0)); OP0(&a, RET);
    Sig go[4]; memcpy(go, vs_out, sizeof vs_out); go[3] = (Sig){ "SV_RenderTargetArrayIndex", 0, 4, 1, 3, 1, 14, 0 }; make(2, 0x50, &a, vs_out, 3, go, 4, NULL, 0);
    if (xlate(&gs, "gs") && have_vk) { CHECK(draw((Shader *[]){ &vs, &gs, &ps }, 3, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, at, 2, 12, 3, 1, 0, false), "không tạo được pipeline vs+gs+ps"); check_pix("vs+gs+ps", 141); }

    // HS: 3 điểm, pha điểm điều khiển, hai pha fork (cạnh có 3 lần chạy) và join; DS nội suy theo tọa độ trọng tâm
    a.n = 0; a.w[a.n++] = HS_DECLS | 1u << 24; a.w[a.n++] = DCL_CP_IN | 3 << 11 | 1u << 24; a.w[a.n++] = DCL_CP_OUT | 3 << 11 | 1u << 24; a.w[a.n++] = DCL_DOMAIN | 2 << 11 | 1u << 24; a.w[a.n++] = DCL_PART | 1 << 11 | 1u << 24; a.w[a.n++] = DCL_TESSPRIM | 3 << 11 | 1u << 24; a.w[a.n++] = DCL_FLAGS | 1 << 11 | 1u << 24; RAWOP(&a, DCL_MAXTESS, fb(8));
    OP0(&a, HS_CP); OP(&a, DCL_IN, (Tok){ { CPID << 12 }, 1 }); for (u32 r = 0; r < 3; r++) OP(&a, DCL_IN, D2(INPUT, 3, r, r == 0 ? 15 : r == 1 ? 3 : 1)); for (int r = 0; r < 3; r++) OP(&a, DCL_OUT, D(OUTPUT, r, r == 0 ? 15 : r == 1 ? 3 : 1)); RAWOP(&a, DCL_TEMPS, 1); OP(&a, MOV, D(TEMP, 0, 1), (Tok){ { CPID << 12 | 1 }, 1 }); for (u32 r = 0; r < 3; r++) OP(&a, MOV, D(OUTPUT, (int)r, r == 0 ? 15 : r == 1 ? 3 : 1), (Tok){ { 2u | 1 << 2 | XYZW << 4 | INPUT << 12 | 2u << 20 | 2u << 22, 2 | 2 << 2 | 1u << 20, 0, r }, 4 }); OP0(&a, RET);
    OP0(&a, HS_FORK); RAWOP(&a, DCL_FORKN, 3); OP(&a, DCL_IN, (Tok){ { FORKID << 12 }, 1 }); for (u32 k = 0; k < 3; k++) opx(&a, DCL_OUT_SIV, (Tok[]){ D(OUTPUT, (int)k, 1) }, 1, (u32[]){ 17 + k }, 1); opx(&a, DCL_RANGE, (Tok[]){ D(OUTPUT, 0, 1) }, 1, (u32[]){ 3 }, 1); RAWOP(&a, DCL_TEMPS, 1); OP(&a, MOV, D(TEMP, 0, 1), (Tok){ { FORKID << 12 | 1 }, 1 }); { Tok t = S1r(OUTPUT, 0, 0, 0, 0); t.w[0] = (t.w[0] & ~0xffcu) | 1 << 4; OP(&a, MOV, t, F4(3, 3, 3, 3)); } OP0(&a, RET);
    OP0(&a, HS_FORK); opx(&a, DCL_OUT_SIV, (Tok[]){ D(OUTPUT, 3, 1) }, 1, (u32[]){ 20 }, 1); OP(&a, DCL_IN, D2(OCP, 3, 2, 1)); OP(&a, DCL_OUT, D(OUTPUT, 3, 2)); OP(&a, MOV, D(OUTPUT, 3, 1), I1(fb(20))); OP(&a, IADD, D(OUTPUT, 3, 2), S2(OCP, 1, 2, X4), I1(1000)); OP0(&a, RET); OP0(&a, HS_JOIN); OP(&a, DCL_IN, D(PATCH, 3, 2)); OP(&a, DCL_OUT, D(OUTPUT, 3, 4)); OP(&a, IADD, D(OUTPUT, 3, 4), S(PATCH, 3, Y4), I1(1)); OP0(&a, RET);
    static const Sig pc[] = { { "SV_TessFactor", 0, 13, 3, 0, 1, 14, 0 }, { "SV_TessFactor", 1, 13, 3, 1, 1, 14, 0 }, { "SV_TessFactor", 2, 13, 3, 2, 1, 14, 0 }, { "SV_InsideTessFactor", 0, 14, 3, 3, 1, 14, 0 }, { "K", 0, 0, 1, 3, 2, 13, 0 }, { "K", 1, 0, 1, 3, 4, 11, 0 } }; make(3, 0x50, &a, vs_out, 3, vs_out, 3, pc, 6); bool ok = xlate(&hs, "hs");
    a.n = 0; a.w[a.n++] = DCL_CP_IN | 3 << 11 | 1u << 24; a.w[a.n++] = DCL_DOMAIN | 2 << 11 | 1u << 24; a.w[a.n++] = DCL_FLAGS | 1 << 11 | 1u << 24; OP(&a, DCL_IN, D(PATCH, 3, 4)); OP(&a, DCL_IN, D0(DOMAIN_PT, 7)); OP(&a, DCL_IN, D2(ICP, 3, 0, 15)); OP(&a, DCL_IN, D2(ICP, 3, 1, 3)); opx(&a, DCL_OUT_SIV, (Tok[]){ D(OUTPUT, 0, 15) }, 1, (u32[]){ 1 }, 1); OP(&a, DCL_OUT, D(OUTPUT, 1, 3)); OP(&a, DCL_OUT, D(OUTPUT, 2, 1)); RAWOP(&a, DCL_TEMPS, 2);
    for (u32 r = 0; r < 2; r++) { OP(&a, MUL, D(TEMP, 0, 15), S0(DOMAIN_PT, Y4), S2(ICP, 1, r, XYZW)); OP(&a, MAD, D(TEMP, 0, 15), S0(DOMAIN_PT, X4), S2(ICP, 0, r, XYZW), S(TEMP, 0, XYZW)); OP(&a, MAD, D(OUTPUT, (int)r, r ? 3 : 15), S0(DOMAIN_PT, Z4), S2(ICP, 2, r, XYZW), S(TEMP, 0, XYZW)); } OP(&a, MOV, D(OUTPUT, 2, 1), S(PATCH, 3, Z4)); OP0(&a, RET); make(4, 0x50, &a, vs_out, 3, vs_out, 3, pc, 6);
    if ((ok &= xlate(&ds, "ds")) && have_vk) { CHECK(draw((Shader *[]){ &vs, &hs, &ds, &ps }, 4, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST, 3, at, 2, 12, 3, 1, 0, false), "không tạo được pipeline có hs+ds"); check_pix("vs+hs+ds+ps", 41 + 1001); }

    static const struct { u32 st; const char *n; u32 ix; u8 s, c, slot; } so[] = { { 0, "TEXCOORD", 0, 0, 2, 0 }, { 0, NULL, 0, 0, 1, 0 }, { 0, "ID", 0, 0, 1, 0 }, { 0, "SV_Position", 0, 1, 3, 0 } }; ShOpts keep = opts; opts.xfb = true; opts.so_decl = so; opts.so_count = 4; opts.so_raster = -1; mk_vs(&vso); // stream output từ VS
    if (vso.code && have_vk && vkCmdBeginTransformFeedbackEXT) { CHECK(draw((Shader *[]){ &vso }, 1, VK_PRIMITIVE_TOPOLOGY_POINT_LIST, 0, at, 2, 12, 3, 1, 0, true), "không tạo được pipeline stream output"); const u32 *p = sobuf.p + 7; CHECK(bf(p[0]) == 12 && bf(p[1]) == 20 && p[3] == 41 && bf(p[4]) == 4 && bf(p[5]) == 2 && bf(p[6]) == 4, "stream output: %g %g %u %g %g %g", bf(p[0]), bf(p[1]), p[3], bf(p[4]), bf(p[5]), bf(p[6])); }
    opts.so_raster = 0; Shader both; mk_vs(&both); if (both.code && have_vk) { CHECK(draw((Shader *[]){ &both, &ps }, 2, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, at, 2, 12, 3, 1, 0, true), "không tạo được pipeline vừa vẽ vừa ghi"); check_pix("vs(stream output)+ps", 41); }
    opts = keep; shader_free(&vs); shader_free(&ps); shader_free(&gs); shader_free(&hs); shader_free(&ds); shader_free(&vso); shader_free(&both);
}

static void valid_test(void) { // mọi lệnh lấy mẫu trên mọi loại ảnh, và các giá trị hệ thống của PS: chỉ cần dịch được và qua spirv-val
    static const struct { u32 dim; int cmp; const char *n; } dm[] = { { 2, 1, "1d" }, { 3, 1, "2d" }, { 5, 0, "3d" }, { 6, 1, "cube" }, { 7, 1, "1da" }, { 8, 1, "2da" }, { 10, 1, "cubea" }, { 4, 0, "2dms" }, { 9, 0, "2dmsa" }, { 1, 0, "tbuf" } };
    for (int q = 0; q < 10; q++) for (int cs = 0; cs < 2; cs++) {
        Asm a; Shader s; a.n = 0; a.w[a.n++] = DCL_FLAGS | (cs ? 0 : 1 << 11) | 1u << 24; u32 d = dm[q].dim; bool g = d == 3 || d == 6 || d == 8 || d == 10, off = d != 6 && d != 10; sampler_dcl(&a, 0, 0); sampler_dcl(&a, 1, 1); opx(&a, DCL_RES | d << 11, (Tok[]){ R1(RSRC, 0) }, 1, (u32[]){ 0x5555 }, 1); opx(&a, DCL_RES | d << 11, (Tok[]){ R1(RSRC, 1) }, 1, (u32[]){ cs ? 0x4444 : 0x3333 }, 1);
        Tok co = cs ? S0(TIDG, XYZW) : S(INPUT, 1, XYZW), T = S(RSRC, 0, XYZW), s0 = R1(SAMP, 0), s1 = R1(SAMP, 1); if (cs) { OP(&a, DCL_IN, D0(TIDG, 7)); RAWOP(&a, DCL_GROUP, 1, 1, 1); opx(&a, DCL_UAV_RAW, (Tok[]){ R1(UAV, 0) }, 1, NULL, 0); } else { OP(&a, DCL_IN_PS | 2 << 11, D(INPUT, 1, 15)); OP(&a, DCL_OUT, D(OUTPUT, 0, 15)); }
        RAWOP(&a, DCL_TEMPS, 4); OP(&a, MOV, D(TEMP, 0, 15), I4(0, 0, 0, 0));
#define USE() OP(&a, ADD, D(TEMP, 0, 15), S(TEMP, 0, XYZW), S(TEMP, 1, XYZW))
        if (d != 4 && d != 9 && d != 1) {
            OP(&a, SAMPLE, D(TEMP, 1, 15), co, T, s0); USE(); if (off) { int at = a.n; OP(&a, SAMPLE, D(TEMP, 1, 7), co, T, s0); memmove(a.w + at + 2, a.w + at + 1, (size_t)(a.n - at - 1) * 4); a.w[at] |= 1u << 31; a.w[at + 1] = 1 | 2 << 9; a.n++; a.w[at] += 1u << 24; USE(); }
            OP(&a, SAMPLE_B, D(TEMP, 1, 15), co, T, s0, I1(0)); USE(); OP(&a, SAMPLE_L, D(TEMP, 1, 1), co, T, s0, I1(0)); USE(); OP(&a, SAMPLE_D, D(TEMP, 1, 15), co, T, s0, co, co); USE(); OP(&a, LOD, D(TEMP, 1, 3), co, T, s0); USE();
            if (dm[q].cmp) { OP(&a, SAMPLE_C_LZ, D(TEMP, 1, 1), co, S(RSRC, 0, X4), s1, S(TEMP, 0, X4)); USE(); OP(&a, SAMPLE_C, D(TEMP, 1, 1), co, S(RSRC, 0, X4), s1, S(TEMP, 0, X4)); USE(); }
            if (g) { OP(&a, GATHER4, D(TEMP, 1, 15), co, T, s0); USE(); OP(&a, GATHER4_C, D(TEMP, 1, 15), co, T, s1, S(TEMP, 0, X4)); USE(); } if (g && off) { OP(&a, GATHER4_PO, D(TEMP, 1, 15), co, S(TEMP, 0, XYZW), T, s0); USE(); OP(&a, GATHER4_PO_C, D(TEMP, 1, 15), co, S(TEMP, 0, XYZW), T, s1, S(TEMP, 0, X4)); USE(); }
            if (d != 6 && d != 10) { OP(&a, LD, D(TEMP, 1, 15), S(TEMP, 0, XYZW), S(RSRC, 1, XYZW)); USE(); }
        } else if (d != 1) { OP(&a, LD_MS, D(TEMP, 1, 15), S(TEMP, 0, XYZW), T, I1(1)); USE(); OP(&a, SAMPLE_INFO, D(TEMP, 1, 1), S(RSRC, 0, X4)); USE(); OP(&a, SAMPLE_POS, D(TEMP, 1, 3), T, S(TEMP, 0, X4)); USE(); } else { OP(&a, LD, D(TEMP, 1, 15), S(TEMP, 0, XYZW), S(RSRC, 1, XYZW)); USE(); OP(&a, BUFINFO, D(TEMP, 1, 1), S(RSRC, 1, X4)); USE(); }
        for (u32 k = 0; k < 3 && d != 1; k++) { OP(&a, RESINFO | k << 11, D(TEMP, 1, 15), I1(0), T); USE(); }
        if (cs) OP(&a, STORE_RAW, D(UAV, 0, 15), I1(0), S(TEMP, 0, XYZW)); else OP(&a, MOV, D(OUTPUT, 0, 15), S(TEMP, 0, XYZW));
        OP0(&a, RET); static const Sig in[] = { { "T", 0, 0, 3, 1, 15, 15, 0 } }, out[] = { { "SV_Target", 0, 64, 3, 0, 15, 0, 0 } }; make(cs ? 5 : 0, 0x50, &a, in, cs ? 0 : 1, out, cs ? 0 : 1, NULL, 0); char nm[32]; snprintf(nm, sizeof nm, "mau_%s_%s", dm[q].n, cs ? "cs" : "ps"); xlate(&s, nm); shader_free(&s);
    }
    for (int k = 0; k < 4; k++) { // giá trị hệ thống, eval, độ sâu; k: oDepth, oDepthGE, oDepthLE, có oStencilRef
        Asm a; Shader s; a.n = 0; a.w[a.n++] = DCL_FLAGS | 1 << 11 | (k == 1 ? 1 << 13 : 0) | 1u << 24; static const u32 sg[4] = { 7, 9, 10, 4 }; for (int j = 0; j < 4; j++) opx(&a, DCL_IN_PS_SGV | 1 << 11, (Tok[]){ D(INPUT, 1, 1 << j) }, 1, &sg[j], 1);
        for (u32 j = 2; j < 8; j++) { OP(&a, DCL_IN_PS | j << 11, D(INPUT, (int)j, 15)); }
        OP(&a, DCL_IN, (Tok){ { COVER << 12 }, 1 }); OP(&a, DCL_OUT, D(OUTPUT, 0, 15)); static const u32 dt[4] = { ODEPTH, 38, 39, ODEPTH }; OP(&a, DCL_OUT, (Tok){ { 1 | dt[k] << 12 }, 1 }); OP(&a, DCL_OUT, (Tok){ { 1 | OMASK << 12 }, 1 }); if (k == 3) OP(&a, DCL_OUT, (Tok){ { 1 | 41 << 12 }, 1 });
        opx(&a, DCL_RANGE, (Tok[]){ D(INPUT, 2, 15) }, 1, (u32[]){ 5 }, 1); RAWOP(&a, DCL_TEMPS, 2); OP(&a, MOV, D(TEMP, 0, 15), S(INPUT, 1, XYZW)); OP(&a, EVAL_SNAP, D(TEMP, 1, 15), S(INPUT, 2, XYZW), I4(3, 0xfffffffb, 0, 0)); USE(); OP(&a, EVAL_SAMP, D(TEMP, 1, 3), S(INPUT, 4, 0x1b), I1(1)); USE(); OP(&a, EVAL_CENT, D(TEMP, 1, 15), mod(S(INPUT, 6, XYZW), 1)); USE(); OP(&a, AND, D(TEMP, 0, 1), S(TEMP, 0, X4), I1(3)); OP(&a, MOV, D(TEMP, 1, 15), S1r(INPUT, 2, XYZW, 0, 0)); USE(); OP(&a, 122, D(TEMP, 1, 15), S(TEMP, 0, XYZW)); USE(); OP(&a, 125, D(TEMP, 1, 15), S(TEMP, 0, XYZW)); USE();
        OP(&a, IADD, D(TEMP, 0, 2), S(TEMP, 0, Y4), (Tok){ { COVER << 12 | 1 }, 1 }); OP(&a, SAMPLE_INFO, D(TEMP, 0, 1), (Tok){ { RAST << 12 | 2 | 1 << 2 | XYZW << 4 }, 1 }); OP(&a, MOV | SAT, D(OUTPUT, 0, 15), S(TEMP, 0, XYZW)); OP(&a, MOV, (Tok){ { 1 | dt[k] << 12 }, 1 }, S(TEMP, 0, X4)); OP(&a, MOV, (Tok){ { 1 | OMASK << 12 }, 1 }, S(TEMP, 0, Y4)); if (k == 3) OP(&a, MOV, (Tok){ { 1 | 41 << 12 }, 1 }, I1(5)); OP0(&a, RET);
        Sig in[7]; for (u32 j = 0; j < 7; j++) in[j] = (Sig){ "T", j, 0, j ? 3 : 1, j + 1, 15, 15, 0 }; static const Sig out[] = { { "SV_Target", 0, 64, 3, 0, 15, 0, 0 }, { "SV_Depth", 0, 65, 3, ~0u, 1, 14, 0 } }; make(0, 0x50, &a, in, 7, out, 2, NULL, 0); char nm[32]; snprintf(nm, sizeof nm, "he_thong_%d", k); xlate(&s, nm); CHECK(s.writes_depth && s.writes_coverage && s.sample_rate && s.early_z == (k == 1), "%s: cờ sai", nm); shader_free(&s);
    }
}

// ---- shader viết bằng HLSL, qua trình biên dịch của engine (chỉ khi liên kết kèm nt_d3dc.c) ----
__attribute__((weak)) u32 hlsl_compile(const char *src, size_t len, const char *file, const char *entry, const char *target, u32 flags, void **blob, size_t *size, char **messages);
static bool hlsl(Shader *s, const char *name, const char *src, const char *target) {
    void *b = NULL; size_t n = 0; char *msg = NULL; memset(s, 0, sizeof *s); u32 hr = hlsl_compile(src, strlen(src), name, "main", target, 0, &b, &n, &msg);
    if (hr >> 31 || !b || n > sizeof box) { printf("  HLSL %s: %s\n", name, msg ? msg : "không có lời báo"); CHECK(false, "%s: trình biên dịch HLSL từ chối (%08x)", name, hr); free(msg); free(b); return false; }
    memcpy(box, b, n); box_n = n; free(b); free(msg); return xlate(s, name);
}
#define HEAD "ByteAddressBuffer I : register(t0); RWByteAddressBuffer O : register(u0);\n"
#define TAIL(expr) "[numthreads(1,1,1)] void main(uint3 id : SV_DispatchThreadID) { uint n = id.x; uint4 v = I.Load4(n * 16); float4 f = asfloat(I.Load4(n * 16 + 4096)); O.Store4(n * 64, asuint(" expr ")); }\n"
static u32 collatz(u32 x) { u32 n = 0; while (x > 1 && n < 200) { x = x & 1 ? 3 * x + 1 : x / 2; n++; } return n; }
static u32 crc_(u32 x) { u32 c = ~0u; for (int k = 0; k < 4; k++) { c ^= x >> (8 * k) & 255; for (int j = 0; j < 8; j++) c = c & 1 ? c >> 1 ^ 0xedb88320u : c >> 1; } return ~c; }
static u32 hv(int q, const u32 *v, const float *f, int c) { // giá trị cần của từng bài HLSL
    switch (q) {
        case 0: return collatz(v[c] % 1000 + 1); case 1: return crc_(v[c]);
        case 2: { float s = 0; for (int k = 0; k < 4; k++) s += f[k] * f[k]; return fb(f[c] / sqrtf(s)); }
        case 3: { static const float m[4][4] = { { 1, 2, 3, 4 }, { 0, 1, 0, -1 }, { 2, 0, 0.5f, 1 }, { -3, 1, 1, 0 } }; float s = 0; for (int k = 0; k < 4; k++) s += f[k] * m[k][c]; return fb(s); }
        case 4: { u32 a[8]; for (int k = 0; k < 8; k++) a[k] = v[k & 3] >> (k & 4 ? 16 : 0) & 0xffff; for (int k = 0; k < 8; k++) for (int j = 0; j < 7 - k; j++) if (a[j] > a[j + 1]) { u32 t = a[j]; a[j] = a[j + 1]; a[j + 1] = t; } return a[c * 2 + 1]; }
        case 5: { int k = (int)(v[c] % 6); return k == 0 ? 7 : k == 1 || k == 2 ? v[c] * 3 : k == 3 ? v[c] ^ 0x55 : k == 4 ? (u32)((i32)v[c] / 7) : (u32)((i32)v[c] % 7); }
        case 6: { u32 x = v[c], r = 0; for (u32 y = 0; y < 5; y++) { if (((x >> y) & 3) == 1) continue; for (u32 z = 0; z < 4; z++) { if ((x >> (y + z) & 1) == 0) break; r += y * 10 + z + 1; } if (r > 60) break; } return r; }
        case 7: { float x = f[c], t = fminf(fmaxf((x + 2) / 4, 0), 1); return fb(t * t * (3 - 2 * t) + (float)(x > 0) - (float)(x < 0)); }
    }
    return 0;
}
static void more_test(void) { // lệnh trước đây mới chỉ qua spirv-val
    Asm a; static const double A[8] = { 1.5, -2.25, 1e100, 3, 0.1, 7, 4294967000.0, 1e-5 }, B[8] = { 2, 0.5, 1e99, 3, 0.3, -7, 4, 1e5 }; if (have_vk) for (int k = 0; k < 8; k++) { memcpy(bin.p + k * 8, &A[k], 8); memcpy(bin.p + k * 8 + 2, &B[k], 8); }
    std_decl(&a, 10, 1); OP(&a, ISHL, D(TEMP, 0, 1), S0(TID, X4), I1(5)); OP(&a, LD_RAW, D(TEMP, 1, 15), S(TEMP, 0, X4), S(RSRC, 0, XYZW)); OP(&a, AND, D(TEMP, 4, 15), S0(TID, X4), I4(1, 2, 0, 0));
    OP(&a, DMOVC, D(TEMP, 2, 15), S(TEMP, 4, XYZW), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); out4(&a, 0, S(TEMP, 2, XYZW)); OP(&a, DFMA, D(TEMP, 2, 3), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee), S(TEMP, 1, 0x44)); OP(&a, DRCP, D(TEMP, 2, 12), S(TEMP, 1, 0xee)); out4(&a, 1, S(TEMP, 2, XYZW));
    OP(&a, DTOU, D(TEMP, 3, 1), S(TEMP, 1, 0x44)); OP(&a, DGE, D(TEMP, 3, 2), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); OP(&a, DNE, D(TEMP, 3, 4), S(TEMP, 1, 0x44), S(TEMP, 1, 0xee)); OP(&a, MOV, D(TEMP, 3, 8), I1(9)); out4(&a, 2, S(TEMP, 3, XYZW)); OP(&a, IADD, D(TEMP, 3, 1), S0(TID, X4), I1(~0u)); OP(&a, UTOD, D(TEMP, 2, 3), S(TEMP, 3, X4)); out4(&a, 3, S(TEMP, 2, XYZW)); OP0(&a, RET);
    cs_groups = 8; if (cs_go(&a, 0x50, "double2")) for (u32 k = 0; k < 8; k++) {
        CHECK(bd(&OUTU(k, 0, 0)) == (k & 1 ? A[k] : B[k]) && bd(&OUTU(k, 0, 2)) == (k & 2 ? A[k] : B[k]), "dmovc %u: %g %g", k, bd(&OUTU(k, 0, 0)), bd(&OUTU(k, 0, 2)));
        CHECK(fabs(bd(&OUTU(k, 1, 0)) - fma(A[k], B[k], A[k])) <= 1e-14 * fabs(fma(A[k], B[k], A[k])) && fabs(bd(&OUTU(k, 1, 2)) * B[k] - 1) < 1e-14, "dfma drcp %u: %g %g", k, bd(&OUTU(k, 1, 0)), bd(&OUTU(k, 1, 2)));
        u32 q = A[k] <= 0 ? 0 : A[k] >= 4294967296.0 ? ~0u : (u32)A[k]; CHECK(OUTU(k, 2, 0) == q && OUTU(k, 2, 1) == M(A[k] >= B[k]) && OUTU(k, 2, 2) == M(A[k] != B[k]), "dtou dge dne %u: %u %x %x", k, OUTU(k, 2, 0), OUTU(k, 2, 1), OUTU(k, 2, 2)); CHECK(bd(&OUTU(k, 3, 0)) == (double)(k - 1u), "utod %u", k);
    }
    cs_groups = 16; std_decl(&a, 10, 1); OPT(&a, DCL_UAV_STR | 1 << 23, R1(UAV, 1), 16); OP(&a, CONSUME, D(TEMP, 1, 1), R1(UAV, 1)); OP(&a, MOV, D(TEMP, 1, 14), I4(0, 3, 3, 3)); out4(&a, 0, S(TEMP, 1, XYZW)); OP0(&a, RET); if (have_vk) bcnt.p[0] = 40;
    if (cs_go(&a, 0x50, "consume")) { u32 seen = 0; for (u32 id = 0; id < 16; id++) { u32 v = OUTU(id, 0, 0); if (v >= 24 && v < 40) seen |= 1u << (v - 24); } CHECK(seen == 0xffff && bcnt.p[0] == 24, "imm_atomic_consume: %x còn %u", seen, bcnt.p[0]); }
    if (have_vk) { mkmore(DIM_1D, VK_IMAGE_TYPE_1D, 4, 1, 1, 1, 1, VK_IMAGE_VIEW_TYPE_1D); mkmore(DIM_3D, VK_IMAGE_TYPE_3D, 4, 4, 4, 1, 1, VK_IMAGE_VIEW_TYPE_3D); mkmore(DIM_CUBE, VK_IMAGE_TYPE_2D, 4, 4, 1, 6, 1, VK_IMAGE_VIEW_TYPE_CUBE); mkmore(DIM_2DMS, VK_IMAGE_TYPE_2D, 4, 4, 1, 1, 4, VK_IMAGE_VIEW_TYPE_2D); }
    static const float dir[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } }; if (have_vk) for (int k = 0; k < 16; k++) for (int c = 0; c < 4; c++) ((float *)bin.p)[k * 4 + c] = c < 3 ? dir[k % 6][c] : 0;
#define RES_(a, r, d) opx(a, DCL_RES | (d) << 11, (Tok[]){ R1(RSRC, r) }, 1, (u32[]){ 0x5555 }, 1)
    std_decl(&a, 10, 1); sampler_dcl(&a, 0, 0); RES_(&a, 1, 2); RES_(&a, 2, 5); RES_(&a, 3, 6); RES_(&a, 4, 4);
    OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(3)); OP(&a, USHR, D(TEMP, 0, 2), S0(TID, X4), I1(2)); OP(&a, MOV, D(TEMP, 0, 12), I4(0, 0, 0, 0)); OP(&a, LD, D(TEMP, 1, 15), S(TEMP, 0, 0xc4), S(RSRC, 2, XYZW)); out4(&a, 0, S(TEMP, 1, XYZW)); // (x, y, x, mức 0)
    OP(&a, LD, D(TEMP, 1, 3), S(TEMP, 0, 0xfc), S(RSRC, 1, XYZW)); OP(&a, ISHL, D(TEMP, 2, 1), S0(TID, X4), I1(4)); OP(&a, LD_RAW, D(TEMP, 2, 15), S(TEMP, 2, X4), S(RSRC, 0, XYZW)); OP(&a, SAMPLE_L, D(TEMP, 1, 12), S(TEMP, 2, XYZW), S(RSRC, 3, 0x44), R1(SAMP, 0), I1(0)); out4(&a, 1, S(TEMP, 1, XYZW));
    OP(&a, LD_MS, D(TEMP, 1, 15), S(TEMP, 0, 0xf4), S(RSRC, 4, XYZW), S(TEMP, 0, X4)); out4(&a, 2, S(TEMP, 1, XYZW)); OP(&a, SAMPLE_POS, D(TEMP, 1, 3), S(RSRC, 4, XYZW), S(TEMP, 0, X4)); OP(&a, SAMPLE_INFO | 1 << 11, D(TEMP, 1, 4), S(RSRC, 4, 0)); OP(&a, SAMPLE_INFO, D(TEMP, 1, 8), S(RSRC, 4, 0)); out4(&a, 3, S(TEMP, 1, XYZW)); OP0(&a, RET);
    if (cs_go(&a, 0x50, "anh_khac")) for (u32 id = 0; id < 16; id++) {
        int x = (int)id & 3, y = (int)id >> 2; static const float ps[4][2] = { { -.125f, -.375f }, { .375f, -.125f }, { -.375f, .125f }, { .125f, .375f } };
        CHECK(bf(OUTU(id, 0, 0)) == texel(0, x, x, y, 0) && bf(OUTU(id, 0, 3)) == texel(0, x, x, y, 3), "ld 3D id %u: %g", id, bf(OUTU(id, 0, 0))); CHECK(bf(OUTU(id, 1, 0)) == texel(0, 0, x, 0, 0), "ld 1D id %u: %g", id, bf(OUTU(id, 1, 0)));
        CHECK(fabsf(bf(OUTU(id, 1, 2)) - ((float)(id % 6) * 100 + 16.5f)) < 0.2f, "sample cube id %u: %g", id, bf(OUTU(id, 1, 2))); CHECK(bf(OUTU(id, 2, 0)) == 5 && bf(OUTU(id, 2, 3)) == 8, "ld_ms id %u: %g", id, bf(OUTU(id, 2, 0)));
        CHECK(bf(OUTU(id, 3, 0)) == ps[x][0] && bf(OUTU(id, 3, 1)) == ps[x][1], "samplepos id %u: %g %g", id, bf(OUTU(id, 3, 0)), bf(OUTU(id, 3, 1))); CHECK(OUTU(id, 3, 2) == 4 && bf(OUTU(id, 3, 3)) == 4, "sampleinfo id %u: %x %x", id, OUTU(id, 3, 2), OUTU(id, 3, 3));
    }
    std_decl(&a, 10, 1); sampler_dcl(&a, 1, 1); RES_(&a, 1, 3); OP(&a, AND, D(TEMP, 0, 1), S0(TID, X4), I1(3)); OP(&a, USHR, D(TEMP, 0, 2), S0(TID, X4), I1(2)); OP(&a, UTOF, D(TEMP, 2, 3), S(TEMP, 0, XYZW)); OP(&a, MAD, D(TEMP, 3, 3), S(TEMP, 2, XYZW), F4(0.25f, 0.25f, 0, 0), F4(0.125f, 0.125f, 0, 0)); OP(&a, MAD, D(TEMP, 2, 3), S(TEMP, 2, XYZW), F4(0.25f, 0.25f, 0, 0), F4(0.25f, 0.25f, 0, 0));
    OP(&a, SAMPLE_C_LZ, D(TEMP, 1, 1), S(TEMP, 3, XYZW), S(RSRC, 1, X4), R1(SAMP, 1), I1(fb(12))); OP(&a, SAMPLE_C, D(TEMP, 1, 2), S(TEMP, 3, XYZW), S(RSRC, 1, X4), R1(SAMP, 1), I1(fb(21))); OP(&a, MOV, D(TEMP, 1, 12), I4(0, 0, 0, 0)); out4(&a, 0, S(TEMP, 1, XYZW)); Tok s1x = { { 2u | 2 << 2 | 0 << 4 | SAMP << 12 | 1u << 20, 1 }, 2 };
    OP(&a, GATHER4_C, D(TEMP, 1, 15), S(TEMP, 2, XYZW), S(RSRC, 1, XYZW), s1x, I1(fb(12))); out4(&a, 1, S(TEMP, 1, XYZW)); OP(&a, GATHER4_PO_C, D(TEMP, 1, 15), S(TEMP, 2, XYZW), I4(1, 0, 0, 0), S(RSRC, 1, XYZW), s1x, I1(fb(12))); out4(&a, 2, S(TEMP, 1, XYZW)); OP0(&a, RET);
    if (cs_go(&a, 0x50, "so_sanh")) for (u32 id = 0; id < 16; id++) {
        int x = (int)id & 3, y = (int)id >> 2; float r = texel(0, 0, x, y, 0); CHECK(bf(OUTU(id, 0, 0)) == (12 <= r) && bf(OUTU(id, 0, 1)) == (21 <= r), "sample_c id %u: %g %g", id, bf(OUTU(id, 0, 0)), bf(OUTU(id, 0, 1)));
        for (int o = 0; o < 2; o++) { int x0 = (x + o) & 3, x1 = (x + o + 1) & 3, y1 = (y + 1) & 3; float g[4] = { texel(0, 0, x0, y1, 0), texel(0, 0, x1, y1, 0), texel(0, 0, x1, y, 0), texel(0, 0, x0, y, 0) }; for (int c = 0; c < 4; c++) CHECK(bf(OUTU(id, 1 + o, c)) == (12 <= g[c]), "gather4_c%s id %u.%d: %g", o ? " có độ dời" : "", id, c, bf(OUTU(id, 1 + o, c))); }
    }
}
static void hlsl_test(void) {
    if (!hlsl_compile) { printf("không kèm trình biên dịch HLSL: bỏ các bài HLSL\n"); return; }
    static const char *const cs[8] = {
        HEAD "uint g(uint x) { uint n = 0; while (x > 1 && n < 200) { x = (x & 1) ? 3 * x + 1 : x / 2; n++; } return n; }\n" TAIL("uint4(g(v.x % 1000 + 1), g(v.y % 1000 + 1), g(v.z % 1000 + 1), g(v.w % 1000 + 1))"),
        HEAD "uint g(uint x) { uint c = 0xffffffff; for (int k = 0; k < 4; k++) { c ^= (x >> (8 * k)) & 255; [loop] for (int j = 0; j < 8; j++) { if (c & 1) c = (c >> 1) ^ 0xedb88320; else c >>= 1; } } return ~c; }\n" TAIL("uint4(g(v.x), g(v.y), g(v.z), g(v.w))"),
        HEAD TAIL("normalize(f)"), HEAD "static const float4x4 m = { 1, 2, 3, 4, 0, 1, 0, -1, 2, 0, 0.5, 1, -3, 1, 1, 0 };\n" TAIL("mul(f, m)"),
        HEAD "uint4 g(uint4 v) { uint a[8]; int k; for (k = 0; k < 8; k++) a[k] = (v[k & 3] >> ((k & 4) ? 16 : 0)) & 0xffff; [loop] for (k = 0; k < 8; k++) [loop] for (int j = 0; j < 7 - k; j++) if (a[j] > a[j + 1]) { uint t = a[j]; a[j] = a[j + 1]; a[j + 1] = t; } return uint4(a[1], a[3], a[5], a[7]); }\n" TAIL("g(v)"),
        HEAD "uint g(uint x) { uint r = 0; switch (x % 6) { case 0: r = 7; break; case 1: case 2: r = x * 3; break; case 3: r = x ^ 0x55; break; case 4: r = (int)x / 7; break; default: r = (int)x % 7; break; } return r; }\n" TAIL("uint4(g(v.x), g(v.y), g(v.z), g(v.w))"),
        HEAD "uint g(uint x) { uint r = 0; [loop] for (uint y = 0; y < 5; y++) { if (((x >> y) & 3) == 1) continue; [loop] for (uint z = 0; z < 4; z++) { if (((x >> (y + z)) & 1) == 0) break; r += y * 10 + z + 1; } if (r > 60) break; } return r; }\n" TAIL("uint4(g(v.x), g(v.y), g(v.z), g(v.w))"),
        HEAD TAIL("smoothstep(-2.0, 2.0, f) + sign(f)") };
    static const char *const nm[8] = { "collatz", "crc", "normalize", "ma_tran", "sap_xep", "switch", "vong_long", "smoothstep" };
    for (int q = 0; q < 8; q++) {
        Shader s; if (!hlsl(&s, nm[q], cs[q], "cs_5_0")) { shader_free(&s); continue; } if (!have_vk) { shader_free(&s); continue; }
        for (u32 k = 0; k < 1024; k++) { bin.p[k] = k & 1 ? rnd() : rnd() % 5000; ((float *)bin.p)[1024 + k] = (float)(i32)(rnd() % 2001 - 1000) / 100; }
        CHECK(run_cs(&s, 64), "%s: không chạy được", nm[q]); int wrong = 0; for (u32 id = 0; id < 64 && !wrong; id++) for (int c = 0; c < 4 && !wrong; c++) { u32 g = OUTU(id, 0, c), e = hv(q, bin.p + id * 4, (float *)bin.p + 1024 + id * 4, c); if (g != e && !(q == 2 || q == 3 || q == 7 ? fabsf(bf(g) - bf(e)) < 1e-4f * (1 + fabsf(bf(e))) : 0)) { printf("  HLSL %s id %u.%d: ra %08x (%g), cần %08x (%g)\n", nm[q], id, c, g, bf(g), e, bf(e)); wrong = 1; } }
        CHECK(!wrong, "HLSL %s: kết quả sai", nm[q]); shader_free(&s);
    }
    static const struct { const char *name, *target, *src; } other[] = {
        { "h_vs", "vs_5_0", "cbuffer C : register(b0) { float4x4 wvp; float4 bones[60]; }; struct O { float4 p : SV_Position; float3 n : NORMAL; float2 t : TEXCOORD0; nointerpolation uint i : ID; float c : SV_ClipDistance0; }; O main(float3 p : POSITION, float3 n : NORMAL, float2 t : TEXCOORD0, uint4 b : BLENDINDICES, float4 w : BLENDWEIGHT, uint i : SV_InstanceID, uint v : SV_VertexID) { O o; float4 q = 0; for (int k = 0; k < 4; k++) { uint r = b[k] * 3; q.x += w[k] * dot(bones[r], float4(p, 1)); q.y += w[k] * dot(bones[r + 1], float4(p, 1)); q.z += w[k] * dot(bones[r + 2], float4(p, 1)); } q.w = 1; o.p = mul(q, wvp); o.n = normalize(n); o.t = t * 2; o.i = i + v; o.c = q.y; return o; }" },
        { "h_ps", "ps_5_0", "Texture2D<float4> A : register(t0); Texture2DArray S : register(t1); TextureCube E : register(t2); SamplerState s : register(s0); SamplerComparisonState c : register(s1); cbuffer C : register(b0) { float3 L; float bias; float4 col; }; struct O { float4 a : SV_Target0; float2 b : SV_Target1; float d : SV_Depth; }; O main(float4 p : SV_Position, float3 n : NORMAL, float2 t : TEXCOORD0, nointerpolation uint i : ID, bool ff : SV_IsFrontFace) { O o; float4 x = A.Sample(s, t); clip(x.a - 0.5); float sh = 0; [unroll] for (int y = -1; y <= 1; y++) for (int z = -1; z <= 1; z++) sh += S.SampleCmpLevelZero(c, float3(t + float2(z, y) * bias, i & 3), 0.5); n = normalize(ff ? n : -n); float3 r = E.SampleLevel(s, reflect(L, n), 2).rgb; o.a = float4(x.rgb * saturate(dot(n, L)) * sh / 9 + r * pow(saturate(n.z), 5), x.a) * col; o.b = float2(ddx(t.x), fwidth(t.y)) + A.Load(int3(p.xy, 0)).xy; o.d = p.z; return o; }" },
        { "h_gs", "gs_5_0", "struct V { float4 p : SV_Position; float2 t : TEXCOORD0; }; [maxvertexcount(4)] void main(point V v[1], inout TriangleStream<V> o, uint id : SV_PrimitiveID) { for (int k = 0; k < 4; k++) { V q; q.p = v[0].p + float4((k & 1) * 0.1, (k >> 1) * 0.1, 0, 0); q.t = float2(k & 1, id); o.Append(q); } o.RestartStrip(); }" },
        { "h_hs", "hs_5_0", "struct V { float4 p : SV_Position; float2 t : TEXCOORD0; }; struct H { float4 p : POS; }; struct K { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; }; K pc(InputPatch<V, 4> v, uint id : SV_PrimitiveID) { K k; for (int j = 0; j < 4; j++) k.e[j] = 1 + length(v[j].p.xy); k.i[0] = k.i[1] = 3; return k; } [domain(\"quad\")] [partitioning(\"fractional_odd\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(4)] [patchconstantfunc(\"pc\")] H main(InputPatch<V, 4> v, uint i : SV_OutputControlPointID) { H h; h.p = v[i].p; return h; }" },
        { "h_ds", "ds_5_0", "struct H { float4 p : POS; }; struct K { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; }; [domain(\"quad\")] float4 main(K k, float2 uv : SV_DomainLocation, const OutputPatch<H, 4> h) : SV_Position { return lerp(lerp(h[0].p, h[1].p, uv.x), lerp(h[2].p, h[3].p, uv.x), uv.y); }" },
        { "h_cs", "cs_5_0", "struct P { float3 pos; float life; uint2 id; }; StructuredBuffer<P> A : register(t0); AppendStructuredBuffer<P> B : register(u0); RWTexture2D<float4> T : register(u1); RWBuffer<uint> H : register(u2); groupshared uint g[64]; [numthreads(8,8,1)] void main(uint3 d : SV_DispatchThreadID, uint i : SV_GroupIndex, uint3 q : SV_GroupID) { g[i] = d.x * d.y; GroupMemoryBarrierWithGroupSync(); uint s = 0; for (uint k = 0; k < 64; k++) s += g[k]; P p = A[i]; p.life -= 0.1; p.pos += float3(q); if (p.life > 0) B.Append(p); T[d.xy] = float4(s, p.pos); uint o; InterlockedAdd(H[s & 15], 1, o); InterlockedMax(g[0], o); }" },
        { "h_vs4", "vs_4_0", "float4 main(float4 p : POSITION, float4 c : COLOR, out float4 oc : COLOR) : SV_Position { oc = c.bgra; return p; }" }, { "h_ps4", "ps_4_0", "Texture2D t; SamplerState s; float4 main(float4 p : SV_Position, float2 u : TEXCOORD) : SV_Target { return t.Sample(s, u) * 0.5 + frac(u.x); }" } };
    for (u32 k = 0; k < sizeof other / sizeof *other; k++) { Shader s; hlsl(&s, other[k].name, other[k].src, other[k].target); shader_free(&s); }
}

static void fuzz_test(u32 rounds) { // shader hỏng: chỉ được trả lỗi, không được sập
    static u8 keep[8][65536]; size_t len[8]; int n = 0, okn = 0; Asm a; Shader s; bool v = have_val; have_val = false; int g0 = good, b0 = bad;
    mk_vs(&s); shader_free(&s); memcpy(keep[n], box, box_n); len[n++] = box_n; mk_ps(&s); shader_free(&s); memcpy(keep[n], box, box_n); len[n++] = box_n; for (int q = 0; q < fuzz_n; q++) { memcpy(keep[n], fuzz_box[q], fuzz_len[q]); len[n++] = fuzz_len[q]; }
    (void)a; for (u32 r = 0; r < rounds; r++) {
        int q = (int)(rnd() % (u32)n); size_t sz = len[q]; u8 *b = malloc(sz); memcpy(b, keep[q], sz); int edits = 1 + (int)(rnd() % 4);
        for (int e = 0; e < edits; e++) { size_t at = rnd() % 4 ? (rnd() % (sz / 4)) * 4 : rnd() % sz; u32 v2 = rnd() % 3 ? rnd() % 256 : rnd(); if (at + 4 <= sz && rnd() & 1) memcpy(b + at, &v2, 4); else b[at] = (u8)v2; }
        if (rnd() % 16 == 0) sz = rnd() % sz;
        if (shader_dxbc(b, sz, &opts, &s)) okn++;
        shader_free(&s); free(b);
    }
    have_val = v; good = g0; bad = b0; CHECK(true, "fuzz"); printf("shader hỏng: %u lượt, %d lượt vẫn dịch được, không sập\n", rounds, okn);
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0); if (argc > 1) tmpdir = argv[1];
    have_val = system("spirv-val --version > /dev/null 2>&1") == 0; have_vk = vk_start(); printf("spirv-val: %s, chạy thật: %s\n", have_val ? "có" : "không", have_vk ? "có" : "không");
    if (!getenv("BO_ALU")) for (int q = 0; q < (int)(sizeof alus / sizeof *alus); q++) for (int v = 0; v < 3; v++) alu_test(q, v);
    flow_test(); mem_test(); dbl_test(); tex_test(); sm51_test(); gfx_test(); valid_test(); more_test(); off_test(); if (!getenv("BO_HLSL")) hlsl_test(); fuzz_test(argc > 2 ? (u32)atoi(argv[2]) : 20000);
    if (n_pipe) printf("dựng %d pipeline compute: %.1f ms, chạy: %.1f ms\n", n_pipe, t_pipe, t_run);
    printf("%d đạt, %d sai\n", good, bad); return bad != 0;
}
