// NDK: aarch64-linux-android29-clang -std=c11 -O2 external189.c -lvulkan -o external189
// Capability query only. Never use the result as a substitute for pixel and lifetime tests.
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int has(const VkExtensionProperties *ext, unsigned count, const char *name) {
    for (unsigned i = 0; i < count; ++i)
        if (!strcmp(name, ext[i].extensionName)) return 1;
    return 0;
}
static int inspect(VkPhysicalDevice gpu, unsigned id) {
    VkPhysicalDeviceProperties prop;
    vkGetPhysicalDeviceProperties(gpu, &prop);
    printf("GPU %u %s api=%u.%u driver=%08x\n", id, prop.deviceName,
           VK_VERSION_MAJOR(prop.apiVersion), VK_VERSION_MINOR(prop.apiVersion), prop.driverVersion);
    if (prop.apiVersion < VK_API_VERSION_1_1) return 1;
    uint32_t n = 0;
    if (vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, NULL)) return 1;
    VkExtensionProperties *extensions = calloc(n ? n : 1, sizeof *extensions);
    if (!extensions) return 1;
    if (vkEnumerateDeviceExtensionProperties(gpu, NULL, &n, extensions)) {
        free(extensions);
        return 1;
    }
    const int semfd = has(extensions, n, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME);
    const int memfd = has(extensions, n, VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME);
    const int ahb = has(extensions, n, VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME);
    free(extensions);
    printf("EXT memory_fd=%d ahb=%d semaphore_fd=%d\n", memfd, ahb, semfd);
    const VkExternalSemaphoreHandleTypeFlagBits sync[] = {
        VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT
    };
    for (unsigned i=0; semfd && i<2; ++i) {
        VkPhysicalDeviceExternalSemaphoreInfo q = {
            .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO, .handleType=sync[i]
        };
        VkExternalSemaphoreProperties r = {.sType=VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES};
        vkGetPhysicalDeviceExternalSemaphoreProperties(gpu, &q, &r);
        printf("SYNC %s import=%d export=%d\n", i ? "sync_fd" : "opaque_fd",
               !!(r.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT),
               !!(r.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT));
    }
    const VkFormat formats[] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM };
    const VkExternalMemoryHandleTypeFlagBits handles[] = {
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID
    };
    const VkImageUsageFlags base = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    const VkImageUsageFlags transfer = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageUsageFlags usages[] = {base, base | transfer, base | transfer | VK_IMAGE_USAGE_STORAGE_BIT};
    for (unsigned h=0; h<2; ++h) {
        if (!(h ? ahb : memfd)) continue;
        for (unsigned f=0; f<2; ++f) for (unsigned u=0; u<3; ++u) {
            VkPhysicalDeviceExternalImageFormatInfo ext = {
                .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, .handleType=handles[h]
            };
            VkPhysicalDeviceImageFormatInfo2 info = {
                .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, .pNext=&ext,
                .format=formats[f], .type=VK_IMAGE_TYPE_2D, .tiling=VK_IMAGE_TILING_OPTIMAL, .usage=usages[u]
            };
            VkExternalImageFormatProperties result = {.sType=VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
            VkImageFormatProperties2 props = {.sType=VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2, .pNext=&result};
            VkResult hr = vkGetPhysicalDeviceImageFormatProperties2(gpu, &info, &props);
            printf("IMAGE %s %s usage=%02x result=%d", h ? "ahb" : "opaque_fd", f ? "BGRA8":"RGBA8", usages[u], hr);
            if (hr == VK_SUCCESS) {
                VkExternalMemoryProperties p = result.externalMemoryProperties;
                VkExternalMemoryFeatureFlags flags = p.externalMemoryFeatures;
                printf(" import=%d export=%d dedicated=%d compatible=%d sample1=%d max=%ux%u",
                    !!(flags & VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT),
                    !!(flags & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT),
                    !!(flags & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT),
                    !!(p.compatibleHandleTypes & handles[h]), !!(props.imageFormatProperties.sampleCounts & VK_SAMPLE_COUNT_1_BIT),
                    props.imageFormatProperties.maxExtent.width, props.imageFormatProperties.maxExtent.height);
            }
            puts("");
            if (hr != VK_SUCCESS && hr != VK_ERROR_FORMAT_NOT_SUPPORTED) return 1;
        }
    }
    return 0;
}

int main(void) {
    VkApplicationInfo app = {.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo info = {.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo=&app};
    VkInstance instance;
    VkResult r = vkCreateInstance(&info, NULL, &instance);
    if (r != VK_SUCCESS) { fprintf(stderr,"vkCreateInstance=%d\n",r); return 1; }
    uint32_t n=0;
    int code=1;
    if (vkEnumeratePhysicalDevices(instance, &n, NULL)==VK_SUCCESS && n) {
        VkPhysicalDevice *gpus = calloc(n, sizeof *gpus);
        if (gpus && vkEnumeratePhysicalDevices(instance, &n, gpus)==VK_SUCCESS && n) {
            code=0;
            for (unsigned i=0;i<n;++i) code |= inspect(gpus[i], i);
        }
        free(gpus);
    }
    vkDestroyInstance(instance, NULL);
    return code;
}
