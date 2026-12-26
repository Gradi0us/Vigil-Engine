// Thử d3d_vk.c ngay trong máy: thiết bị, bảng định dạng đối chiếu với driver, bộ cấp bộ nhớ dưới nhiều luồng, đường đưa ảnh ra cửa sổ.
// gcc -std=gnu11 -O2 -I. -I../core tests/vk_thu.c d3d_vk.c -lpthread -ldl -lm
#include "../d3d.h"
#include <time.h>
#include <unistd.h>
#include <math.h>

u64 dvk_memory_used(void);
bool trace_api; __thread Thread *self; char vg_root[1024];
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("HỎNG dòng %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---- giả phần cửa sổ của engine ----
static u32 last_px[64 * 64]; static int shown, win_w = 64, win_h = 64; static double show_at[64];
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
void log_api(const char *f, ...) { (void)f; }
bool gui_client_size(u64 h, int *w, int *g) { *w = win_w; *g = win_h; return h == 1; }
bool gui_present_image(u64 h, const u32 *px, int w, int g, int pitch) { if (h != 1 || w != 64 || g != 64 || pitch != 256) return false; memcpy(last_px, px, sizeof(last_px)); show_at[shown & 63] = ms(); shown++; return true; }
typedef struct { void (*fn)(void *); void *arg; } Start;
static void *run(void *p) { Start s = *(Start *)p; free(p); s.fn(s.arg); return NULL; }
bool thread_start_host(void (*fn)(void *), void *arg) { Start *s = malloc(sizeof(*s)); s->fn = fn; s->arg = arg; pthread_t t; if (pthread_create(&t, NULL, run, s)) return false; pthread_detach(t); return true; }

static Dev *d;
static void formats(void) {
    int rows = 0, odd = 0;
    for (u32 i = 0; i < 192; i++) {
        const DxFmt *f = dx_format(i);
        if (!f) continue;
        rows++;
        VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 };
        d->vkGetPhysicalDeviceFormatProperties2(d->phys, f->vk, &p);
        const VkFormatFeatureFlags t = p.formatProperties.optimalTilingFeatures;
        const bool want = f->bw == 1 || d->bc;
        if (want && i != 5 && i != 6 && i != 7 && i != 8) CHECK(t & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT, "%s: driver không cho lấy mẫu", f->name);
        else if (!(t & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) odd++;
        if (f->depth) { d->vkGetPhysicalDeviceFormatProperties2(d->phys, f->depth, &p); CHECK(p.formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT, "%s: không làm depth được", f->name); }
        if (f->typeless) { const DxFmt *o = dx_format(f->typeless); CHECK(o && o->typeless == f->typeless && o->bytes == f->bytes && o->bw == f->bw, "%s: họ typeless sai", f->name); }
        // Cỡ theo driver: ảnh linear 64x4 cho biết byte mỗi khối (không áp dụng cho depth, vì cách cất là chuyện của GPU)
        if (!f->depth && want) {
            VkImageCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = f->vk, .extent = { 256, 16, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .tiling = VK_IMAGE_TILING_LINEAR, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
            VkImage im; if (d->vkCreateImage(d->h, &ci, NULL, &im)) continue;
            VkImageSubresource s = { 1, 0, 0 }; VkSubresourceLayout l; d->vkGetImageSubresourceLayout(d->h, im, &s, &l);
            CHECK(l.rowPitch >= dx_row_pitch(f, 256) && l.rowPitch < dx_row_pitch(f, 256) + 256, "%s: mỗi hàng %llu byte, driver nói %llu", f->name, (unsigned long long)dx_row_pitch(f, 256), (unsigned long long)l.rowPitch);
            d->vkDestroyImage(d->h, im, NULL);
        }
    }
    CHECK(rows >= 98, "chỉ có %d định dạng", rows);
    CHECK(dx_format_of(VK_FORMAT_R8G8B8A8_UNORM) == 28 && dx_format_of(VK_FORMAT_B8G8R8A8_UNORM) == 87 && dx_format_of(VK_FORMAT_R32_SFLOAT) == 41 && dx_format_of(VK_FORMAT_R8_UNORM) == 61 && dx_format_of(VK_FORMAT_BC7_SRGB_BLOCK) == 99, "dx_format_of sai");
    CHECK(dx_slice_size(dx_format(71), 5, 5) == 32 && dx_row_pitch(dx_format(98), 1) == 16 && dx_row_pitch(dx_format(28), 3) == 12, "cỡ hàng sai");
    static const u32 nine[] = { 21, 22, 23, 24, 25, 26, 28, 31, 32, 33, 34, 35, 36, 50, 51, 81, 60, 63, 64, 110, 111, 112, 113, 114, 115, 116, 70, 71, 75, 77, 80, 82, 0x31545844, 0x33545844, 0x35545844, 0x31495441, 0x32495441, 0x5a544e49, 0x4c4c554e, 0x5a574152 };
    for (size_t i = 0; i < sizeof(nine) / 4; i++) { u32 x; CHECK(d3d9_format(nine[i], &x), "D3DFORMAT %u thiếu", nine[i]); }
    CHECK(!d3d9_format(41, NULL) && !d3d9_format(0, NULL), "P8 không được có");
    printf("định dạng: %d dòng, %d dòng driver không lấy mẫu được\n", rows, odd);
}
typedef struct { u32 seed; int n, bad; } Job;
static u32 rnd(u32 *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static void *churn(void *p) {
    Job *j = p; enum { N = 300 }; GpuMem m[N]; memset(m, 0, sizeof(m));
    for (int i = 0; i < j->n; i++) {
        const u32 k = rnd(&j->seed) % N;
        if (m[k].block) {
            if (m[k].map) { const u32 *w = m[k].map; for (u64 b = 0; b < m[k].size / 4; b += 251) j->bad += w[b] != (u32)(m[k].off + k + (u64)(uintptr_t)m[k].mem); }
            gpu_free(d, &m[k]); CHECK(!m[k].block && !m[k].mem, "gpu_free không dọn");
            continue;
        }
        VkMemoryRequirements q = { .size = 16 + rnd(&j->seed) % (rnd(&j->seed) % 40 ? 60000 : 3000000), .alignment = 4ull << (rnd(&j->seed) % 11), .memoryTypeBits = ~0u };
        const int kind = (int)(rnd(&j->seed) % 3); const bool linear = kind || rnd(&j->seed) & 1;
        if (!gpu_alloc(d, &q, kind, linear, false, 0, 0, &m[k])) { j->bad++; continue; }
        if (m[k].off & (q.alignment - 1) || m[k].size < q.size || (kind && !m[k].map)) j->bad++;
        if (!m[k].coherent && (m[k].off | m[k].size) % d->props.limits.nonCoherentAtomSize) j->bad++;
        if (m[k].map) { u32 *w = m[k].map; for (u64 b = 0; b < m[k].size / 4; b += 251) w[b] = (u32)(m[k].off + k + (u64)(uintptr_t)m[k].mem); }
    }
    for (int k = 0; k < N; k++) gpu_free(d, &m[k]);
    return NULL;
}
static void memory(void) {
    pthread_t t[4]; Job j[4]; const u64 before = dvk_memory_used(); double a = ms();
    for (u32 i = 0; i < 4; i++) { j[i] = (Job){ 77 + i * 1234567, 20000, 0 }; pthread_create(&t[i], NULL, churn, &j[i]); }
    for (int i = 0; i < 4; i++) { pthread_join(t[i], NULL); CHECK(!j[i].bad, "luồng %d: %d lần cấp sai hoặc dữ liệu bị đè", i, j[i].bad); }
    CHECK(dvk_memory_used() == before, "còn sót %llu byte", (unsigned long long)(dvk_memory_used() - before));
    printf("bộ nhớ: 80000 lượt cấp và trả trên 4 luồng, %.0f ms\n", ms() - a);
    if (d->mem.memoryTypes[0].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) { // giả GPU có bộ nhớ không tự đồng bộ
        const VkMemoryPropertyFlags keep = d->mem.memoryTypes[0].propertyFlags; const u64 atom = d->props.limits.nonCoherentAtomSize;
        d->mem.memoryTypes[0].propertyFlags &= ~(u32)VK_MEMORY_PROPERTY_HOST_COHERENT_BIT; d->props.limits.nonCoherentAtomSize = 256;
        Job k = { 99, 20000, 0 }; churn(&k); CHECK(!k.bad, "bộ nhớ không tự đồng bộ: %d lần sai", k.bad);
        d->mem.memoryTypes[0].propertyFlags = keep; d->props.limits.nonCoherentAtomSize = atom;
    }
    VkImageCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = { 2048, 2048, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
    VkImage im; GpuMem m; CHECK(!d->vkCreateImage(d->h, &ci, NULL, &im), "ảnh");
    VkImageMemoryRequirementsInfo2 qi = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = im }; VkMemoryRequirements2 q = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 }; d->vkGetImageMemoryRequirements2(d->h, &qi, &q);
    CHECK(gpu_alloc(d, &q.memoryRequirements, MEM_GPU, false, true, im, 0, &m) && !m.off, "khối riêng");
    VkBindImageMemoryInfo b = { .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, .image = im, .memory = m.mem, .memoryOffset = m.off }; CHECK(!d->vkBindImageMemory2(d->h, 1, &b), "gắn ảnh");
    d->vkDestroyImage(d->h, im, NULL); gpu_free(d, &m);
}
// Đường swapchain của driver (VIGIL_VK_WSI=driver) không đi qua gui_present_image: đọc ngược ảnh ngay trước khi driver nhận nó
static PFN_vkQueuePresentKHR real_present; static u32 seen_px;
// Android xoay màn hình thì khung nào cũng trả SUBOPTIMAL: engine không được dựng lại swapchain vì thế (hai lần: mở, rồi đổi nhịp ở khung 3)
static PFN_vkCreateSwapchainKHR real_chain; static int chains;
static VkResult VKAPI_PTR spy_chain(VkDevice h, const VkSwapchainCreateInfoKHR *c, const VkAllocationCallbacks *a, VkSwapchainKHR *o) { chains++; return real_chain(h, c, a, o); }
static VkResult VKAPI_PTR spy_present(VkQueue q, const VkPresentInfoKHR *p) { // nơi gọi đang giữ queue_mu
    VkImage im[8]; u32 n = 8; d->vkGetSwapchainImagesKHR(d->h, p->pSwapchains[0], &n, im); d->vkQueueWaitIdle(q);
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 64 * 64 * 4, .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT }; VkBuffer b; d->vkCreateBuffer(d->h, &bi, NULL, &b); GpuMem m;
    VkBufferMemoryRequirementsInfo2 qi = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = b }; VkMemoryRequirements2 mq = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 }; d->vkGetBufferMemoryRequirements2(d->h, &qi, &mq); gpu_alloc(d, &mq.memoryRequirements, MEM_READBACK, true, false, 0, 0, &m);
    VkBindBufferMemoryInfo w = { .sType = VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO, .buffer = b, .memory = m.mem, .memoryOffset = m.off }; d->vkBindBufferMemory2(d->h, 1, &w);
    VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = d->family }; VkCommandPool pool; d->vkCreateCommandPool(d->h, &pi, NULL, &pool); VkCommandBufferAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 }; VkCommandBuffer cmd; d->vkAllocateCommandBuffers(d->h, &a, &cmd);
    VkCommandBufferBeginInfo cb = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; d->vkBeginCommandBuffer(cmd, &cb); VkBufferImageCopy2 z = { .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, .imageSubresource = { 1, 0, 0, 1 }, .imageExtent = { 1, 1, 1 }, .imageOffset = { 60, 60, 0 } };
    VkCopyImageToBufferInfo2 c = { .sType = VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = im[p->pImageIndices[0]], .srcImageLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .dstBuffer = b, .regionCount = 1, .pRegions = &z }; d->vkCmdCopyImageToBuffer2(cmd, &c); d->vkEndCommandBuffer(cmd);
    VkCommandBufferSubmitInfo cs = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cmd }; VkSubmitInfo2 si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &cs }; d->vkQueueSubmit2(q, 1, &si, 0); d->vkQueueWaitIdle(q);
    seen_px = *(u32 *)m.map; shown++;
    d->vkDestroyCommandPool(d->h, pool, NULL); d->vkDestroyBuffer(d->h, b, NULL); gpu_free(d, &m);
    const VkResult r = real_present(q, p); return r ? r : VK_SUBOPTIMAL_KHR;
}
static void show(VkFormat fmt, VkClearColorValue c, u32 want, int tol) {
    VkImageCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt, .extent = { 64, 64, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT };
    VkImage im; GpuMem m; if (d->vkCreateImage(d->h, &ci, NULL, &im)) { CHECK(0, "ảnh dạng %d", fmt); return; }
    VkImageMemoryRequirementsInfo2 qi = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = im }; VkMemoryRequirements2 q = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 }; d->vkGetImageMemoryRequirements2(d->h, &qi, &q);
    gpu_alloc(d, &q.memoryRequirements, MEM_GPU, false, false, 0, 0, &m);
    VkBindImageMemoryInfo b = { .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, .image = im, .memory = m.mem, .memoryOffset = m.off }; d->vkBindImageMemory2(d->h, 1, &b);
    VkCommandPoolCreateInfo p = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = d->family }; VkCommandPool pool; d->vkCreateCommandPool(d->h, &p, NULL, &pool);
    VkCommandBufferAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1 }; VkCommandBuffer cmd; d->vkAllocateCommandBuffers(d->h, &a, &cmd);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; d->vkBeginCommandBuffer(cmd, &bi);
    VkImageMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .image = im, .subresourceRange = { 1, 0, 1, 0, 1 } };
    VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &mb }; d->vkCmdPipelineBarrier2(cmd, &di);
    d->vkCmdClearColorImage(cmd, im, VK_IMAGE_LAYOUT_GENERAL, &c, 1, &mb.subresourceRange);
#ifdef VET_TEST
    if (getenv("VIGIL_VET_TEST")) {
        gpu_mark(d, cmd, 11, 20, 1);
        gpu_mark(d, cmd, 0, 0, 0);
        gpu_mark(d, cmd, 12, 21, 0xabcd);
    }
#endif
    d->vkEndCommandBuffer(cmd);
    VkCommandBufferSubmitInfo cs = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cmd }; VkSubmitInfo2 si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &cs };
    pthread_mutex_lock(&d->queue_mu); d->vkQueueSubmit2(d->queue, 1, &si, 0); pthread_mutex_unlock(&d->queue_mu);
    Swap *s = swap_new(d, 1); const int from = shown, had = chains; double t0 = ms(); u32 r = 0;
    for (int i = 0; i < 13; i++) r |= swap_present(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, 64, 64, i >= 3 ? 1 : 0);
    swap_wait_latency(s, 0);
    const double took = ms() - t0;
    CHECK(!r, "swap_present trả %08x", r);
    if (!getenv("VIGIL_VK_WSI")) {
        CHECK(shown - from == 13, "hiện %d khung", shown - from);
        CHECK(took > 140 && took < 400, "nhịp 60 Hz: 10 khung mất %.0f ms", took);
        bool ok = true; for (int i = 0; i < 4096; i++) for (int k = 0; k < 24; k += 8) ok &= abs((int)(last_px[i] >> k & 255) - (int)(want >> k & 255)) <= tol;
        CHECK(ok, "dạng %d: màu %08x, đáng lẽ %08x", fmt, last_px[0], want);
    }
    else { // dạng ảnh của surface có thể là RGBA hay BGRA
        CHECK(shown - from == 13, "driver nhận %d khung", shown - from);
        CHECK(chains - had <= 2, "13 khung SUBOPTIMAL mà dựng swapchain %d lần", chains - had);
        const u32 other = (want & 0xff00) | (want & 0xff) << 16 | want >> 16; int off[2] = { 0, 0 };
        for (int k = 0; k < 24; k += 8) { const int v = (int)(seen_px >> k & 255), a = abs(v - (int)(want >> k & 255)), b = abs(v - (int)(other >> k & 255)); if (a > off[0]) off[0] = a; if (b > off[1]) off[1] = b; }
        CHECK(off[0] <= tol || off[1] <= tol, "dạng %d qua swapchain của driver: màu %08x, đáng lẽ %08x", fmt, seen_px, want);
    }
    win_w = 0; CHECK(swap_present(s, im, VK_IMAGE_LAYOUT_GENERAL, fmt, 64, 64, 0) == 0x087A0001u, "cửa sổ thu nhỏ"); win_w = 64;
    swap_free(s);
    d->vkQueueWaitIdle(d->queue);
#ifdef VET_TEST
    if (getenv("VIGIL_VET_TEST")) { extern void vet_force(void); vet_force(); }
#endif
    d->vkDestroyCommandPool(d->h, pool, NULL); d->vkDestroyImage(d->h, im, NULL); gpu_free(d, &m);
}
// Bộ nhớ đệm pipeline phải nằm lại trên đĩa. lavapipe không cất gì trong đó, nên giả một driver có dữ liệu; tệp của lần chạy trước được dev_get nạp thật.
static VkResult VKAPI_PTR fake_cache(VkDevice h, VkPipelineCache c, size_t *n, void *p) { (void)h; (void)c; if (p) for (size_t i = 0; i < 5000; i++) ((u8 *)p)[i] = (u8)(i * 7); *n = 5000; return VK_SUCCESS; }
static void cache(void) {
    if (!*vg_root) return;
    char path[1200]; snprintf(path, sizeof(path), "%s/ProgramData/vigil-pipeline-%08x.bin", vg_root, d->props.deviceID ^ d->props.vendorID << 16);
    printf("đệm pipeline: %s tệp của lần trước\n", access(path, R_OK) ? "chưa có" : "đã có");
    PFN_vkGetPipelineCacheData own = d->vkGetPipelineCacheData; d->vkGetPipelineCacheData = fake_cache;
    swap_free(swap_new(d, 1)); // đóng swapchain là lúc cất
    d->vkGetPipelineCacheData = own;
    FILE *f = fopen(path, "rb"); u8 b[6000]; const size_t n = f ? fread(b, 1, sizeof(b), f) : 0;
    if (f) fclose(f);
    bool ok = n == 5056; for (size_t i = 0; ok && i < 5000; i++) ok = b[56 + i] == (u8)(i * 7);
    CHECK(ok, "tệp đệm pipeline %zu byte", n);
}
int main(void) {
    static Thread fake; self = &fake;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (getenv("VIGIL_ROOT")) snprintf(vg_root, sizeof(vg_root), "%s", getenv("VIGIL_ROOT"));
    d = dev_get();
    if (!d) { printf("không có Vulkan\n"); return 1; }
    printf("%s, Vulkan %u.%u, %d MB, họ hàng đợi %u; xfb %d clip %d border %d divisor %d robust2 %d null %d mutable %d cond %d dyn3 %d budget %d bc %d; %d/%d kiểu bộ nhớ/vùng\n", d->name, d->api >> 22, d->api >> 12 & 1023, d->gpu_memory_mb, d->family,
        d->xfb, d->depth_clip, d->custom_border, d->vertex_divisor, d->robust2, d->null_descriptor, d->mutable_desc, d->conditional, d->ext_dyn3, d->mem_budget, d->bc, d->mem.memoryTypeCount, d->mem.memoryHeapCount);
    formats(); memory(); cache();
    if (getenv("VIGIL_VK_WSI")) { real_present = d->vkQueuePresentKHR; d->vkQueuePresentKHR = spy_present; real_chain = d->vkCreateSwapchainKHR; d->vkCreateSwapchainKHR = spy_chain; }
    const VkClearColorValue c = { .float32 = { 1, .5f, 0, 1 } };
    show(VK_FORMAT_B8G8R8A8_UNORM, c, 0xff8000, 1); show(VK_FORMAT_R8G8B8A8_UNORM, c, 0xff8000, 1); show(VK_FORMAT_R8G8B8A8_SRGB, c, 0xffbc00, 1); show(VK_FORMAT_A2B10G10R10_UNORM_PACK32, c, 0xff8000, 1);
    show(VK_FORMAT_R16G16B16A16_SFLOAT, c, 0xffbc00, 1); show(VK_FORMAT_R5G6B5_UNORM_PACK16, c, 0xff8000, 8);
    printf("%s: %d kiểm, %d hỏng\n", fails ? "HỎNG" : "ĐẠT", checks, fails);
    return fails != 0;
}
