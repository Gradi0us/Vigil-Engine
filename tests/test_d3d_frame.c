// From repo root: cc -O2 -ffunction-sections -fdata-sections -Icore tests/test_d3d_frame.c -Wl,--gc-sections -o /tmp/check_frame -lm -pthread -ldl
#include "../engine/d3d_vk.c"
#include <assert.h>

static unsigned waits, resets, destroys, fault;
static VkResult wait_mock(VkDevice d, u32 n, const VkFence *v, VkBool32 all, u64 ns) {
    (void)d;
    assert(n == 1 && *v && all && ns == UINT64_MAX);
    waits++;
    return fault == 4 ? VK_ERROR_DEVICE_LOST : VK_SUCCESS;
}
static VkResult reset_mock(VkDevice d, u32 n, const VkFence *v) {
    (void)d;
    assert(n == 1 && *v);
    resets++;
    return fault == 5 ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
static VkResult pool_mock(VkDevice d, const VkCommandPoolCreateInfo *i, const VkAllocationCallbacks *a, VkCommandPool *p) {
    (void)d; (void)i; (void)a;
    *p = (VkCommandPool)1;
    return fault == 1 ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
static void destroy_mock(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) {
    (void)d; (void)a;
    assert(p == (VkCommandPool)1);
    destroys++;
}
static VkResult allocate_mock(VkDevice d, const VkCommandBufferAllocateInfo *i, VkCommandBuffer *cmd) {
    (void)d;
    assert(i->commandPool && i->commandBufferCount == 1);
    *cmd = (VkCommandBuffer)2;
    return fault == 2 ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
static VkResult fence_mock(VkDevice d, const VkFenceCreateInfo *i, const VkAllocationCallbacks *a, VkFence *f) {
    (void)d; (void)i; (void)a;
    *f = (VkFence)3;
    return fault == 3 ? VK_ERROR_OUT_OF_HOST_MEMORY : VK_SUCCESS;
}
static VkResult pool_reset_mock(VkDevice d, VkCommandPool p, VkCommandPoolResetFlags flags) {
    (void)d; (void)flags;
    assert(p == (VkCommandPool)1);
    return VK_SUCCESS;
}
static VkResult begin_mock(VkCommandBuffer cmd, const VkCommandBufferBeginInfo *i) {
    (void)i;
    assert(cmd == (VkCommandBuffer)2);
    return VK_SUCCESS;
}
int main(void) {
    Dev d = { .vkWaitForFences = wait_mock, .vkResetFences = reset_mock,
              .vkCreateCommandPool = pool_mock, .vkDestroyCommandPool = destroy_mock,
              .vkAllocateCommandBuffers = allocate_mock, .vkCreateFence = fence_mock,
              .vkResetCommandPool = pool_reset_mock, .vkBeginCommandBuffer = begin_mock };
    Frame slot = {0};
    for (fault = 1; fault <= 3; fault++) {
        assert(frame_init(&d, &slot) == VK_ERROR_OUT_OF_HOST_MEMORY);
        assert(!slot.pool && !slot.cmd && !slot.fence);
        assert(destroys == fault - 1);
    }
    fault = 0;
    assert(!frame_init(&d, &slot));
    slot.busy = true;
    fault = 4;
    assert(frame_retire(&d, &slot) == VK_ERROR_DEVICE_LOST && slot.busy && !resets);
    fault = 5;
    assert(frame_retire(&d, &slot) == VK_ERROR_OUT_OF_HOST_MEMORY && slot.busy);
    fault = 0;
    waits = resets = 0;
    Frame slots[FRAMES] = {0};
    unsigned old = 0;
    for (unsigned h = 0; h < 1000; h++) {
        Frame *o = h < DEPTH ? NULL : &slots[(h - DEPTH) % FRAMES];
        Frame *f = &slots[h % FRAMES];
        old += (h >= DEPTH) + (h >= FRAMES);
        assert(!frame_retire(&d, o) && !frame_retire(&d, f));
        assert(!f->busy);
        *f = slot;
    }
    assert(waits == 1000 - DEPTH && waits == resets);
    printf("1000 native presents, mock dispatch waits %u -> %u, resets %u\n", old, waits, resets);
    return 0;
}
