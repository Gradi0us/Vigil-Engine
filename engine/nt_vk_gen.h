// Tệp sinh ra bởi tools/vksinh.py từ vk.xml của Khronos (Apache-2.0 hoặc MIT), bản 275. Không sửa tay.
#pragma once

#define VK_ACCESS_HOST_READ_BIT 0x2000
#define VK_ACCESS_MEMORY_WRITE_BIT 0x10000
#define VK_ACCESS_TRANSFER_READ_BIT 0x800
#define VK_ACCESS_TRANSFER_WRITE_BIT 0x1000
#define VK_BUFFER_USAGE_TRANSFER_DST_BIT 0x2
#define VK_COLOR_SPACE_SRGB_NONLINEAR_KHR 0
#define VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT 0x1
#define VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT 0x2
#define VK_ERROR_EXTENSION_NOT_PRESENT -7
#define VK_ERROR_INCOMPATIBLE_DRIVER -9
#define VK_ERROR_INITIALIZATION_FAILED -3
#define VK_ERROR_MEMORY_MAP_FAILED -5
#define VK_ERROR_NATIVE_WINDOW_IN_USE_KHR -1000000001
#define VK_ERROR_OUT_OF_DATE_KHR -1000001004
#define VK_ERROR_OUT_OF_DEVICE_MEMORY -2
#define VK_ERROR_OUT_OF_HOST_MEMORY -1
#define VK_ERROR_SURFACE_LOST_KHR -1000000000
#define VK_FORMAT_A2B10G10R10_UNORM_PACK32 64
#define VK_FORMAT_B8G8R8A8_SRGB 50
#define VK_FORMAT_B8G8R8A8_UNORM 44
#define VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT 0x80
#define VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT 0x2
#define VK_FORMAT_R8G8B8A8_SRGB 43
#define VK_FORMAT_R8G8B8A8_UNORM 37
#define VK_IMAGE_ASPECT_COLOR_BIT 0x1
#define VK_IMAGE_CREATE_EXTENDED_USAGE_BIT 0x100
#define VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT 0x8
#define VK_IMAGE_LAYOUT_PRESENT_SRC_KHR 1000001002
#define VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL 6
#define VK_IMAGE_TILING_OPTIMAL 0
#define VK_IMAGE_TYPE_2D 1
#define VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT 0x10
#define VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT 0x80
#define VK_IMAGE_USAGE_SAMPLED_BIT 0x4
#define VK_IMAGE_USAGE_STORAGE_BIT 0x8
#define VK_IMAGE_USAGE_TRANSFER_DST_BIT 0x2
#define VK_IMAGE_USAGE_TRANSFER_SRC_BIT 0x1
#define VK_INCOMPLETE 5
#define VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT 0x1
#define VK_MEMORY_PROPERTY_HOST_CACHED_BIT 0x8
#define VK_MEMORY_PROPERTY_HOST_COHERENT_BIT 0x4
#define VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT 0x2
#define VK_NOT_READY 1
#define VK_PIPELINE_STAGE_ALL_COMMANDS_BIT 0x10000
#define VK_PIPELINE_STAGE_HOST_BIT 0x4000
#define VK_PIPELINE_STAGE_TRANSFER_BIT 0x1000
#define VK_PRESENT_MODE_FIFO_KHR 2
#define VK_PRESENT_MODE_FIFO_RELAXED_KHR 3
#define VK_PRESENT_MODE_IMMEDIATE_KHR 0
#define VK_PRESENT_MODE_MAILBOX_KHR 1
#define VK_QUEUE_COMPUTE_BIT 0x2
#define VK_QUEUE_GRAPHICS_BIT 0x1
#define VK_QUEUE_TRANSFER_BIT 0x4
#define VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_SWAPCHAIN_INFO_KHR 1000060009
#define VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO 12
#define VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER 44
#define VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO 40
#define VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO 42
#define VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO 39
#define VK_STRUCTURE_TYPE_DEBUG_REPORT_CALLBACK_CREATE_INFO_EXT 1000011000
#define VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT 1000128004
#define VK_STRUCTURE_TYPE_FENCE_CREATE_INFO 8
#define VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO 14
#define VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO 1000147000
#define VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER 45
#define VK_STRUCTURE_TYPE_IMAGE_SWAPCHAIN_CREATE_INFO_KHR 1000060008
#define VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT 1000178000
#define VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE 6
#define VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO 5
#define VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO 1000127001
#define VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT 1000178001
#define VK_STRUCTURE_TYPE_MEMORY_MAP_INFO_KHR 1000271000
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT 1000178002
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 1000059000
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR 1000294001
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR 1000248000
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 1000059001
#define VK_STRUCTURE_TYPE_PRESENT_ID_KHR 1000294000
#define VK_STRUCTURE_TYPE_SUBMIT_INFO 4
#define VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT 1000255000
#define VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR 0x4
#define VK_TIMEOUT 2
#define VK_WHOLE_SIZE (~0ULL)

typedef u32 VkStructureType;
typedef u64 VkSwapchainKHR;
typedef u64 VkSemaphore;
typedef u64 VkFence;
typedef struct VkAcquireNextImageInfoKHR { VkStructureType sType; const void* pNext; VkSwapchainKHR swapchain; uint64_t timeout; VkSemaphore semaphore; VkFence fence; uint32_t deviceMask; } VkAcquireNextImageInfoKHR;
_Static_assert(sizeof(VkAcquireNextImageInfoKHR) == 56, "VkAcquireNextImageInfoKHR");
typedef struct VkBaseInStructure { VkStructureType sType; const struct VkBaseInStructure* pNext; } VkBaseInStructure;
_Static_assert(sizeof(VkBaseInStructure) == 16, "VkBaseInStructure");
typedef u64 VkImage;
typedef u64 VkDeviceMemory;
typedef u64 VkDeviceSize;
typedef struct VkBindImageMemoryInfo { VkStructureType sType; const void* pNext; VkImage image; VkDeviceMemory memory; VkDeviceSize memoryOffset; } VkBindImageMemoryInfo;
_Static_assert(sizeof(VkBindImageMemoryInfo) == 40, "VkBindImageMemoryInfo");
typedef struct VkBindImageMemorySwapchainInfoKHR { VkStructureType sType; const void* pNext; VkSwapchainKHR swapchain; uint32_t imageIndex; } VkBindImageMemorySwapchainInfoKHR;
_Static_assert(sizeof(VkBindImageMemorySwapchainInfoKHR) == 32, "VkBindImageMemorySwapchainInfoKHR");
typedef u32 VkBufferCreateFlags;
typedef u32 VkBufferUsageFlags;
typedef u32 VkSharingMode;
typedef struct VkBufferCreateInfo { VkStructureType sType; const void* pNext; VkBufferCreateFlags flags; VkDeviceSize size; VkBufferUsageFlags usage; VkSharingMode sharingMode; uint32_t queueFamilyIndexCount; const uint32_t* pQueueFamilyIndices; } VkBufferCreateInfo;
_Static_assert(sizeof(VkBufferCreateInfo) == 56, "VkBufferCreateInfo");
typedef u32 VkImageAspectFlags;
typedef struct VkImageSubresourceLayers { VkImageAspectFlags aspectMask; uint32_t mipLevel; uint32_t baseArrayLayer; uint32_t layerCount; } VkImageSubresourceLayers;
_Static_assert(sizeof(VkImageSubresourceLayers) == 16, "VkImageSubresourceLayers");
typedef struct VkOffset3D { int32_t x; int32_t y; int32_t z; } VkOffset3D;
_Static_assert(sizeof(VkOffset3D) == 12, "VkOffset3D");
typedef struct VkExtent3D { uint32_t width; uint32_t height; uint32_t depth; } VkExtent3D;
_Static_assert(sizeof(VkExtent3D) == 12, "VkExtent3D");
typedef struct VkBufferImageCopy { VkDeviceSize bufferOffset; uint32_t bufferRowLength; uint32_t bufferImageHeight; VkImageSubresourceLayers imageSubresource; VkOffset3D imageOffset; VkExtent3D imageExtent; } VkBufferImageCopy;
_Static_assert(sizeof(VkBufferImageCopy) == 56, "VkBufferImageCopy");
typedef u32 VkAccessFlags;
typedef u64 VkBuffer;
typedef struct VkBufferMemoryBarrier { VkStructureType sType; const void* pNext; VkAccessFlags srcAccessMask; VkAccessFlags dstAccessMask; uint32_t srcQueueFamilyIndex; uint32_t dstQueueFamilyIndex; VkBuffer buffer; VkDeviceSize offset; VkDeviceSize size; } VkBufferMemoryBarrier;
_Static_assert(sizeof(VkBufferMemoryBarrier) == 56, "VkBufferMemoryBarrier");
typedef u64 VkCommandPool;
typedef u32 VkCommandBufferLevel;
typedef struct VkCommandBufferAllocateInfo { VkStructureType sType; const void* pNext; VkCommandPool commandPool; VkCommandBufferLevel level; uint32_t commandBufferCount; } VkCommandBufferAllocateInfo;
_Static_assert(sizeof(VkCommandBufferAllocateInfo) == 32, "VkCommandBufferAllocateInfo");
typedef u32 VkCommandBufferUsageFlags;
typedef struct VkCommandBufferBeginInfo { VkStructureType sType; const void* pNext; VkCommandBufferUsageFlags flags; const void* pInheritanceInfo; } VkCommandBufferBeginInfo;
_Static_assert(sizeof(VkCommandBufferBeginInfo) == 32, "VkCommandBufferBeginInfo");
typedef u32 VkCommandPoolCreateFlags;
typedef struct VkCommandPoolCreateInfo { VkStructureType sType; const void* pNext; VkCommandPoolCreateFlags flags; uint32_t queueFamilyIndex; } VkCommandPoolCreateInfo;
_Static_assert(sizeof(VkCommandPoolCreateInfo) == 24, "VkCommandPoolCreateInfo");
typedef u32 VkDebugReportFlagsEXT;
typedef u64 PFN_vkDebugReportCallbackEXT;
typedef struct VkDebugReportCallbackCreateInfoEXT { VkStructureType sType; const void* pNext; VkDebugReportFlagsEXT flags; PFN_vkDebugReportCallbackEXT pfnCallback; void* pUserData; } VkDebugReportCallbackCreateInfoEXT;
_Static_assert(sizeof(VkDebugReportCallbackCreateInfoEXT) == 40, "VkDebugReportCallbackCreateInfoEXT");
typedef u64 VkDebugReportCallbackEXT;
typedef u32 VkDebugUtilsMessengerCreateFlagsEXT;
typedef u32 VkDebugUtilsMessageSeverityFlagsEXT;
typedef u32 VkDebugUtilsMessageTypeFlagsEXT;
typedef u64 PFN_vkDebugUtilsMessengerCallbackEXT;
typedef struct VkDebugUtilsMessengerCreateInfoEXT { VkStructureType sType; const void* pNext; VkDebugUtilsMessengerCreateFlagsEXT flags; VkDebugUtilsMessageSeverityFlagsEXT messageSeverity; VkDebugUtilsMessageTypeFlagsEXT messageType; PFN_vkDebugUtilsMessengerCallbackEXT pfnUserCallback; void* pUserData; } VkDebugUtilsMessengerCreateInfoEXT;
_Static_assert(sizeof(VkDebugUtilsMessengerCreateInfoEXT) == 48, "VkDebugUtilsMessengerCreateInfoEXT");
typedef u64 VkDebugUtilsMessengerEXT;
typedef u64 VkDevice;
typedef u32 VkDeviceCreateFlags;
typedef u32 VkDeviceQueueCreateFlags;
typedef struct VkDeviceQueueCreateInfo { VkStructureType sType; const void* pNext; VkDeviceQueueCreateFlags flags; uint32_t queueFamilyIndex; uint32_t queueCount; const float* pQueuePriorities; } VkDeviceQueueCreateInfo;
_Static_assert(sizeof(VkDeviceQueueCreateInfo) == 40, "VkDeviceQueueCreateInfo");
typedef struct VkDeviceCreateInfo { VkStructureType sType; const void* pNext; VkDeviceCreateFlags flags; uint32_t queueCreateInfoCount; const VkDeviceQueueCreateInfo* pQueueCreateInfos; uint32_t enabledLayerCount; const char* const* ppEnabledLayerNames; uint32_t enabledExtensionCount; const char* const* ppEnabledExtensionNames; const void* pEnabledFeatures; } VkDeviceCreateInfo;
_Static_assert(sizeof(VkDeviceCreateInfo) == 72, "VkDeviceCreateInfo");
typedef u32 VkDeviceGroupPresentModeFlagsKHR;
typedef struct VkDeviceGroupPresentCapabilitiesKHR { VkStructureType sType; void* pNext; uint32_t presentMask[32]; VkDeviceGroupPresentModeFlagsKHR modes; } VkDeviceGroupPresentCapabilitiesKHR;
_Static_assert(sizeof(VkDeviceGroupPresentCapabilitiesKHR) == 152, "VkDeviceGroupPresentCapabilitiesKHR");
typedef struct VkDeviceQueueInfo2 { VkStructureType sType; const void* pNext; VkDeviceQueueCreateFlags flags; uint32_t queueFamilyIndex; uint32_t queueIndex; } VkDeviceQueueInfo2;
_Static_assert(sizeof(VkDeviceQueueInfo2) == 32, "VkDeviceQueueInfo2");
typedef struct VkExtensionProperties { char extensionName[256]; uint32_t specVersion; } VkExtensionProperties;
_Static_assert(sizeof(VkExtensionProperties) == 260, "VkExtensionProperties");
typedef struct VkExtent2D { uint32_t width; uint32_t height; } VkExtent2D;
_Static_assert(sizeof(VkExtent2D) == 8, "VkExtent2D");
typedef u32 VkFenceCreateFlags;
typedef struct VkFenceCreateInfo { VkStructureType sType; const void* pNext; VkFenceCreateFlags flags; } VkFenceCreateInfo;
_Static_assert(sizeof(VkFenceCreateInfo) == 24, "VkFenceCreateInfo");
typedef u32 VkFormatFeatureFlags;
typedef struct VkFormatProperties { VkFormatFeatureFlags linearTilingFeatures; VkFormatFeatureFlags optimalTilingFeatures; VkFormatFeatureFlags bufferFeatures; } VkFormatProperties;
_Static_assert(sizeof(VkFormatProperties) == 12, "VkFormatProperties");
typedef u32 VkImageCreateFlags;
typedef u32 VkImageType;
typedef u32 VkFormat;
typedef u32 VkSampleCountFlagBits;
typedef u32 VkImageTiling;
typedef u32 VkImageUsageFlags;
typedef u32 VkImageLayout;
typedef struct VkImageCreateInfo { VkStructureType sType; const void* pNext; VkImageCreateFlags flags; VkImageType imageType; VkFormat format; VkExtent3D extent; uint32_t mipLevels; uint32_t arrayLayers; VkSampleCountFlagBits samples; VkImageTiling tiling; VkImageUsageFlags usage; VkSharingMode sharingMode; uint32_t queueFamilyIndexCount; const uint32_t* pQueueFamilyIndices; VkImageLayout initialLayout; } VkImageCreateInfo;
_Static_assert(sizeof(VkImageCreateInfo) == 88, "VkImageCreateInfo");
typedef struct VkImageFormatListCreateInfo { VkStructureType sType; const void* pNext; uint32_t viewFormatCount; const VkFormat* pViewFormats; } VkImageFormatListCreateInfo;
_Static_assert(sizeof(VkImageFormatListCreateInfo) == 32, "VkImageFormatListCreateInfo");
typedef struct VkImageSubresourceRange { VkImageAspectFlags aspectMask; uint32_t baseMipLevel; uint32_t levelCount; uint32_t baseArrayLayer; uint32_t layerCount; } VkImageSubresourceRange;
_Static_assert(sizeof(VkImageSubresourceRange) == 20, "VkImageSubresourceRange");
typedef struct VkImageMemoryBarrier { VkStructureType sType; const void* pNext; VkAccessFlags srcAccessMask; VkAccessFlags dstAccessMask; VkImageLayout oldLayout; VkImageLayout newLayout; uint32_t srcQueueFamilyIndex; uint32_t dstQueueFamilyIndex; VkImage image; VkImageSubresourceRange subresourceRange; } VkImageMemoryBarrier;
_Static_assert(sizeof(VkImageMemoryBarrier) == 72, "VkImageMemoryBarrier");
typedef struct VkImageSwapchainCreateInfoKHR { VkStructureType sType; const void* pNext; VkSwapchainKHR swapchain; } VkImageSwapchainCreateInfoKHR;
_Static_assert(sizeof(VkImageSwapchainCreateInfoKHR) == 24, "VkImageSwapchainCreateInfoKHR");
typedef u32 VkExternalMemoryHandleTypeFlagBits;
typedef struct VkImportMemoryHostPointerInfoEXT { VkStructureType sType; const void* pNext; VkExternalMemoryHandleTypeFlagBits handleType; void* pHostPointer; } VkImportMemoryHostPointerInfoEXT;
_Static_assert(sizeof(VkImportMemoryHostPointerInfoEXT) == 32, "VkImportMemoryHostPointerInfoEXT");
typedef u64 VkInstance;
typedef u32 VkInstanceCreateFlags;
typedef struct VkInstanceCreateInfo { VkStructureType sType; const void* pNext; VkInstanceCreateFlags flags; const void* pApplicationInfo; uint32_t enabledLayerCount; const char* const* ppEnabledLayerNames; uint32_t enabledExtensionCount; const char* const* ppEnabledExtensionNames; } VkInstanceCreateInfo;
_Static_assert(sizeof(VkInstanceCreateInfo) == 64, "VkInstanceCreateInfo");
typedef struct VkMappedMemoryRange { VkStructureType sType; const void* pNext; VkDeviceMemory memory; VkDeviceSize offset; VkDeviceSize size; } VkMappedMemoryRange;
_Static_assert(sizeof(VkMappedMemoryRange) == 40, "VkMappedMemoryRange");
typedef struct VkMemoryAllocateInfo { VkStructureType sType; const void* pNext; VkDeviceSize allocationSize; uint32_t memoryTypeIndex; } VkMemoryAllocateInfo;
_Static_assert(sizeof(VkMemoryAllocateInfo) == 32, "VkMemoryAllocateInfo");
typedef struct VkMemoryDedicatedAllocateInfo { VkStructureType sType; const void* pNext; VkImage image; VkBuffer buffer; } VkMemoryDedicatedAllocateInfo;
_Static_assert(sizeof(VkMemoryDedicatedAllocateInfo) == 32, "VkMemoryDedicatedAllocateInfo");
typedef struct VkMemoryHostPointerPropertiesEXT { VkStructureType sType; void* pNext; uint32_t memoryTypeBits; } VkMemoryHostPointerPropertiesEXT;
_Static_assert(sizeof(VkMemoryHostPointerPropertiesEXT) == 24, "VkMemoryHostPointerPropertiesEXT");
typedef u32 VkMemoryMapFlags;
typedef struct VkMemoryMapInfoKHR { VkStructureType sType; const void* pNext; VkMemoryMapFlags flags; VkDeviceMemory memory; VkDeviceSize offset; VkDeviceSize size; } VkMemoryMapInfoKHR;
_Static_assert(sizeof(VkMemoryMapInfoKHR) == 48, "VkMemoryMapInfoKHR");
typedef struct VkMemoryRequirements { VkDeviceSize size; VkDeviceSize alignment; uint32_t memoryTypeBits; } VkMemoryRequirements;
_Static_assert(sizeof(VkMemoryRequirements) == 24, "VkMemoryRequirements");
typedef struct VkPhysicalDeviceExternalMemoryHostPropertiesEXT { VkStructureType sType; void* pNext; VkDeviceSize minImportedHostPointerAlignment; } VkPhysicalDeviceExternalMemoryHostPropertiesEXT;
_Static_assert(sizeof(VkPhysicalDeviceExternalMemoryHostPropertiesEXT) == 24, "VkPhysicalDeviceExternalMemoryHostPropertiesEXT");
typedef u32 VkBool32;
typedef struct VkPhysicalDeviceFeatures { VkBool32 robustBufferAccess; VkBool32 fullDrawIndexUint32; VkBool32 imageCubeArray; VkBool32 independentBlend; VkBool32 geometryShader; VkBool32 tessellationShader; VkBool32 sampleRateShading; VkBool32 dualSrcBlend; VkBool32 logicOp; VkBool32 multiDrawIndirect; VkBool32 drawIndirectFirstInstance; VkBool32 depthClamp; VkBool32 depthBiasClamp; VkBool32 fillModeNonSolid; VkBool32 depthBounds; VkBool32 wideLines; VkBool32 largePoints; VkBool32 alphaToOne; VkBool32 multiViewport; VkBool32 samplerAnisotropy; VkBool32 textureCompressionETC2; VkBool32 textureCompressionASTC_LDR; VkBool32 textureCompressionBC; VkBool32 occlusionQueryPrecise; VkBool32 pipelineStatisticsQuery; VkBool32 vertexPipelineStoresAndAtomics; VkBool32 fragmentStoresAndAtomics; VkBool32 shaderTessellationAndGeometryPointSize; VkBool32 shaderImageGatherExtended; VkBool32 shaderStorageImageExtendedFormats; VkBool32 shaderStorageImageMultisample; VkBool32 shaderStorageImageReadWithoutFormat; VkBool32 shaderStorageImageWriteWithoutFormat; VkBool32 shaderUniformBufferArrayDynamicIndexing; VkBool32 shaderSampledImageArrayDynamicIndexing; VkBool32 shaderStorageBufferArrayDynamicIndexing; VkBool32 shaderStorageImageArrayDynamicIndexing; VkBool32 shaderClipDistance; VkBool32 shaderCullDistance; VkBool32 shaderFloat64; VkBool32 shaderInt64; VkBool32 shaderInt16; VkBool32 shaderResourceResidency; VkBool32 shaderResourceMinLod; VkBool32 sparseBinding; VkBool32 sparseResidencyBuffer; VkBool32 sparseResidencyImage2D; VkBool32 sparseResidencyImage3D; VkBool32 sparseResidency2Samples; VkBool32 sparseResidency4Samples; VkBool32 sparseResidency8Samples; VkBool32 sparseResidency16Samples; VkBool32 sparseResidencyAliased; VkBool32 variableMultisampleRate; VkBool32 inheritedQueries; } VkPhysicalDeviceFeatures;
_Static_assert(sizeof(VkPhysicalDeviceFeatures) == 220, "VkPhysicalDeviceFeatures");
typedef struct VkPhysicalDeviceFeatures2 { VkStructureType sType; void* pNext; VkPhysicalDeviceFeatures features; } VkPhysicalDeviceFeatures2;
_Static_assert(sizeof(VkPhysicalDeviceFeatures2) == 240, "VkPhysicalDeviceFeatures2");
typedef u32 VkMemoryPropertyFlags;
typedef struct VkMemoryType { VkMemoryPropertyFlags propertyFlags; uint32_t heapIndex; } VkMemoryType;
_Static_assert(sizeof(VkMemoryType) == 8, "VkMemoryType");
typedef u32 VkMemoryHeapFlags;
typedef struct VkMemoryHeap { VkDeviceSize size; VkMemoryHeapFlags flags; } VkMemoryHeap;
_Static_assert(sizeof(VkMemoryHeap) == 16, "VkMemoryHeap");
typedef struct VkPhysicalDeviceMemoryProperties { uint32_t memoryTypeCount; VkMemoryType memoryTypes[32]; uint32_t memoryHeapCount; VkMemoryHeap memoryHeaps[16]; } VkPhysicalDeviceMemoryProperties;
_Static_assert(sizeof(VkPhysicalDeviceMemoryProperties) == 520, "VkPhysicalDeviceMemoryProperties");
typedef struct VkPhysicalDevicePresentIdFeaturesKHR { VkStructureType sType; void* pNext; VkBool32 presentId; } VkPhysicalDevicePresentIdFeaturesKHR;
_Static_assert(sizeof(VkPhysicalDevicePresentIdFeaturesKHR) == 24, "VkPhysicalDevicePresentIdFeaturesKHR");
typedef struct VkPhysicalDevicePresentWaitFeaturesKHR { VkStructureType sType; void* pNext; VkBool32 presentWait; } VkPhysicalDevicePresentWaitFeaturesKHR;
_Static_assert(sizeof(VkPhysicalDevicePresentWaitFeaturesKHR) == 24, "VkPhysicalDevicePresentWaitFeaturesKHR");
typedef u32 VkPhysicalDeviceType;
typedef u32 VkSampleCountFlags;
typedef struct VkPhysicalDeviceLimits { uint32_t maxImageDimension1D; uint32_t maxImageDimension2D; uint32_t maxImageDimension3D; uint32_t maxImageDimensionCube; uint32_t maxImageArrayLayers; uint32_t maxTexelBufferElements; uint32_t maxUniformBufferRange; uint32_t maxStorageBufferRange; uint32_t maxPushConstantsSize; uint32_t maxMemoryAllocationCount; uint32_t maxSamplerAllocationCount; VkDeviceSize bufferImageGranularity; VkDeviceSize sparseAddressSpaceSize; uint32_t maxBoundDescriptorSets; uint32_t maxPerStageDescriptorSamplers; uint32_t maxPerStageDescriptorUniformBuffers; uint32_t maxPerStageDescriptorStorageBuffers; uint32_t maxPerStageDescriptorSampledImages; uint32_t maxPerStageDescriptorStorageImages; uint32_t maxPerStageDescriptorInputAttachments; uint32_t maxPerStageResources; uint32_t maxDescriptorSetSamplers; uint32_t maxDescriptorSetUniformBuffers; uint32_t maxDescriptorSetUniformBuffersDynamic; uint32_t maxDescriptorSetStorageBuffers; uint32_t maxDescriptorSetStorageBuffersDynamic; uint32_t maxDescriptorSetSampledImages; uint32_t maxDescriptorSetStorageImages; uint32_t maxDescriptorSetInputAttachments; uint32_t maxVertexInputAttributes; uint32_t maxVertexInputBindings; uint32_t maxVertexInputAttributeOffset; uint32_t maxVertexInputBindingStride; uint32_t maxVertexOutputComponents; uint32_t maxTessellationGenerationLevel; uint32_t maxTessellationPatchSize; uint32_t maxTessellationControlPerVertexInputComponents; uint32_t maxTessellationControlPerVertexOutputComponents; uint32_t maxTessellationControlPerPatchOutputComponents; uint32_t maxTessellationControlTotalOutputComponents; uint32_t maxTessellationEvaluationInputComponents; uint32_t maxTessellationEvaluationOutputComponents; uint32_t maxGeometryShaderInvocations; uint32_t maxGeometryInputComponents; uint32_t maxGeometryOutputComponents; uint32_t maxGeometryOutputVertices; uint32_t maxGeometryTotalOutputComponents; uint32_t maxFragmentInputComponents; uint32_t maxFragmentOutputAttachments; uint32_t maxFragmentDualSrcAttachments; uint32_t maxFragmentCombinedOutputResources; uint32_t maxComputeSharedMemorySize; uint32_t maxComputeWorkGroupCount[3]; uint32_t maxComputeWorkGroupInvocations; uint32_t maxComputeWorkGroupSize[3]; uint32_t subPixelPrecisionBits; uint32_t subTexelPrecisionBits; uint32_t mipmapPrecisionBits; uint32_t maxDrawIndexedIndexValue; uint32_t maxDrawIndirectCount; float maxSamplerLodBias; float maxSamplerAnisotropy; uint32_t maxViewports; uint32_t maxViewportDimensions[2]; float viewportBoundsRange[2]; uint32_t viewportSubPixelBits; size_t minMemoryMapAlignment; VkDeviceSize minTexelBufferOffsetAlignment; VkDeviceSize minUniformBufferOffsetAlignment; VkDeviceSize minStorageBufferOffsetAlignment; int32_t minTexelOffset; uint32_t maxTexelOffset; int32_t minTexelGatherOffset; uint32_t maxTexelGatherOffset; float minInterpolationOffset; float maxInterpolationOffset; uint32_t subPixelInterpolationOffsetBits; uint32_t maxFramebufferWidth; uint32_t maxFramebufferHeight; uint32_t maxFramebufferLayers; VkSampleCountFlags framebufferColorSampleCounts; VkSampleCountFlags framebufferDepthSampleCounts; VkSampleCountFlags framebufferStencilSampleCounts; VkSampleCountFlags framebufferNoAttachmentsSampleCounts; uint32_t maxColorAttachments; VkSampleCountFlags sampledImageColorSampleCounts; VkSampleCountFlags sampledImageIntegerSampleCounts; VkSampleCountFlags sampledImageDepthSampleCounts; VkSampleCountFlags sampledImageStencilSampleCounts; VkSampleCountFlags storageImageSampleCounts; uint32_t maxSampleMaskWords; VkBool32 timestampComputeAndGraphics; float timestampPeriod; uint32_t maxClipDistances; uint32_t maxCullDistances; uint32_t maxCombinedClipAndCullDistances; uint32_t discreteQueuePriorities; float pointSizeRange[2]; float lineWidthRange[2]; float pointSizeGranularity; float lineWidthGranularity; VkBool32 strictLines; VkBool32 standardSampleLocations; VkDeviceSize optimalBufferCopyOffsetAlignment; VkDeviceSize optimalBufferCopyRowPitchAlignment; VkDeviceSize nonCoherentAtomSize; } VkPhysicalDeviceLimits;
_Static_assert(sizeof(VkPhysicalDeviceLimits) == 504, "VkPhysicalDeviceLimits");
typedef struct VkPhysicalDeviceSparseProperties { VkBool32 residencyStandard2DBlockShape; VkBool32 residencyStandard2DMultisampleBlockShape; VkBool32 residencyStandard3DBlockShape; VkBool32 residencyAlignedMipSize; VkBool32 residencyNonResidentStrict; } VkPhysicalDeviceSparseProperties;
_Static_assert(sizeof(VkPhysicalDeviceSparseProperties) == 20, "VkPhysicalDeviceSparseProperties");
typedef struct VkPhysicalDeviceProperties { uint32_t apiVersion; uint32_t driverVersion; uint32_t vendorID; uint32_t deviceID; VkPhysicalDeviceType deviceType; char deviceName[256]; uint8_t pipelineCacheUUID[16]; VkPhysicalDeviceLimits limits; VkPhysicalDeviceSparseProperties sparseProperties; } VkPhysicalDeviceProperties;
_Static_assert(sizeof(VkPhysicalDeviceProperties) == 824, "VkPhysicalDeviceProperties");
typedef struct VkPhysicalDeviceProperties2 { VkStructureType sType; void* pNext; VkPhysicalDeviceProperties properties; } VkPhysicalDeviceProperties2;
_Static_assert(sizeof(VkPhysicalDeviceProperties2) == 840, "VkPhysicalDeviceProperties2");
typedef u64 VkSurfaceKHR;
typedef struct VkPhysicalDeviceSurfaceInfo2KHR { VkStructureType sType; const void* pNext; VkSurfaceKHR surface; } VkPhysicalDeviceSurfaceInfo2KHR;
_Static_assert(sizeof(VkPhysicalDeviceSurfaceInfo2KHR) == 24, "VkPhysicalDeviceSurfaceInfo2KHR");
typedef struct VkPresentIdKHR { VkStructureType sType; const void* pNext; uint32_t swapchainCount; const uint64_t* pPresentIds; } VkPresentIdKHR;
_Static_assert(sizeof(VkPresentIdKHR) == 32, "VkPresentIdKHR");
typedef i32 VkResult;
typedef struct VkPresentInfoKHR { VkStructureType sType; const void* pNext; uint32_t waitSemaphoreCount; const VkSemaphore* pWaitSemaphores; uint32_t swapchainCount; const VkSwapchainKHR* pSwapchains; const uint32_t* pImageIndices; VkResult* pResults; } VkPresentInfoKHR;
_Static_assert(sizeof(VkPresentInfoKHR) == 64, "VkPresentInfoKHR");
typedef u32 VkQueueFlags;
typedef struct VkQueueFamilyProperties { VkQueueFlags queueFlags; uint32_t queueCount; uint32_t timestampValidBits; VkExtent3D minImageTransferGranularity; } VkQueueFamilyProperties;
_Static_assert(sizeof(VkQueueFamilyProperties) == 24, "VkQueueFamilyProperties");
typedef struct VkOffset2D { int32_t x; int32_t y; } VkOffset2D;
_Static_assert(sizeof(VkOffset2D) == 8, "VkOffset2D");
typedef struct VkRect2D { VkOffset2D offset; VkExtent2D extent; } VkRect2D;
_Static_assert(sizeof(VkRect2D) == 16, "VkRect2D");
typedef u32 VkPipelineStageFlags;
typedef u64 VkCommandBuffer;
typedef struct VkSubmitInfo { VkStructureType sType; const void* pNext; uint32_t waitSemaphoreCount; const VkSemaphore* pWaitSemaphores; const VkPipelineStageFlags* pWaitDstStageMask; uint32_t commandBufferCount; const VkCommandBuffer* pCommandBuffers; uint32_t signalSemaphoreCount; const VkSemaphore* pSignalSemaphores; } VkSubmitInfo;
_Static_assert(sizeof(VkSubmitInfo) == 72, "VkSubmitInfo");
typedef u32 VkSurfaceTransformFlagsKHR;
typedef u32 VkSurfaceTransformFlagBitsKHR;
typedef u32 VkCompositeAlphaFlagsKHR;
typedef struct VkSurfaceCapabilitiesKHR { uint32_t minImageCount; uint32_t maxImageCount; VkExtent2D currentExtent; VkExtent2D minImageExtent; VkExtent2D maxImageExtent; uint32_t maxImageArrayLayers; VkSurfaceTransformFlagsKHR supportedTransforms; VkSurfaceTransformFlagBitsKHR currentTransform; VkCompositeAlphaFlagsKHR supportedCompositeAlpha; VkImageUsageFlags supportedUsageFlags; } VkSurfaceCapabilitiesKHR;
_Static_assert(sizeof(VkSurfaceCapabilitiesKHR) == 52, "VkSurfaceCapabilitiesKHR");
typedef struct VkSurfaceCapabilities2KHR { VkStructureType sType; void* pNext; VkSurfaceCapabilitiesKHR surfaceCapabilities; } VkSurfaceCapabilities2KHR;
_Static_assert(sizeof(VkSurfaceCapabilities2KHR) == 72, "VkSurfaceCapabilities2KHR");
typedef u32 VkColorSpaceKHR;
typedef struct VkSurfaceFormatKHR { VkFormat format; VkColorSpaceKHR colorSpace; } VkSurfaceFormatKHR;
_Static_assert(sizeof(VkSurfaceFormatKHR) == 8, "VkSurfaceFormatKHR");
typedef struct VkSurfaceFormat2KHR { VkStructureType sType; void* pNext; VkSurfaceFormatKHR surfaceFormat; } VkSurfaceFormat2KHR;
_Static_assert(sizeof(VkSurfaceFormat2KHR) == 24, "VkSurfaceFormat2KHR");
typedef u32 VkSwapchainCreateFlagsKHR;
typedef u32 VkCompositeAlphaFlagBitsKHR;
typedef u32 VkPresentModeKHR;
typedef struct VkSwapchainCreateInfoKHR { VkStructureType sType; const void* pNext; VkSwapchainCreateFlagsKHR flags; VkSurfaceKHR surface; uint32_t minImageCount; VkFormat imageFormat; VkColorSpaceKHR imageColorSpace; VkExtent2D imageExtent; uint32_t imageArrayLayers; VkImageUsageFlags imageUsage; VkSharingMode imageSharingMode; uint32_t queueFamilyIndexCount; const uint32_t* pQueueFamilyIndices; VkSurfaceTransformFlagBitsKHR preTransform; VkCompositeAlphaFlagBitsKHR compositeAlpha; VkPresentModeKHR presentMode; VkBool32 clipped; VkSwapchainKHR oldSwapchain; } VkSwapchainCreateInfoKHR;
_Static_assert(sizeof(VkSwapchainCreateInfoKHR) == 104, "VkSwapchainCreateInfoKHR");
typedef u32 VkWin32SurfaceCreateFlagsKHR;
typedef u64 HINSTANCE;
typedef u64 HWND;
typedef struct VkWin32SurfaceCreateInfoKHR { VkStructureType sType; const void* pNext; VkWin32SurfaceCreateFlagsKHR flags; HINSTANCE hinstance; HWND hwnd; } VkWin32SurfaceCreateInfoKHR;
_Static_assert(sizeof(VkWin32SurfaceCreateInfoKHR) == 40, "VkWin32SurfaceCreateInfoKHR");
typedef u32 VkDependencyFlags;
typedef struct VkMemoryBarrier { VkStructureType sType; const void* pNext; VkAccessFlags srcAccessMask; VkAccessFlags dstAccessMask; } VkMemoryBarrier;
_Static_assert(sizeof(VkMemoryBarrier) == 24, "VkMemoryBarrier");
typedef u64 VkPhysicalDevice;
typedef u64 VkQueue;
typedef struct VkBindSparseInfo { VkStructureType sType; const void* pNext; uint32_t waitSemaphoreCount; const VkSemaphore* pWaitSemaphores; uint32_t bufferBindCount; const void* pBufferBinds; uint32_t imageOpaqueBindCount; const void* pImageOpaqueBinds; uint32_t imageBindCount; const void* pImageBinds; uint32_t signalSemaphoreCount; const VkSemaphore* pSignalSemaphores; } VkBindSparseInfo;
_Static_assert(sizeof(VkBindSparseInfo) == 96, "VkBindSparseInfo");
typedef u32 VkSubmitFlags;
typedef struct VkSubmitInfo2 { VkStructureType sType; const void* pNext; VkSubmitFlags flags; uint32_t waitSemaphoreInfoCount; const void* pWaitSemaphoreInfos; uint32_t commandBufferInfoCount; const void* pCommandBufferInfos; uint32_t signalSemaphoreInfoCount; const void* pSignalSemaphoreInfos; } VkSubmitInfo2;
_Static_assert(sizeof(VkSubmitInfo2) == 64, "VkSubmitInfo2");

typedef VkResult (*PFN_vkAcquireNextImageKHR)(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex);
typedef VkResult (*PFN_vkAllocateCommandBuffers)(VkDevice device, const VkCommandBufferAllocateInfo* pAllocateInfo, VkCommandBuffer* pCommandBuffers);
typedef VkResult (*PFN_vkAllocateMemory)(VkDevice device, const VkMemoryAllocateInfo* pAllocateInfo, const void *pAllocator, VkDeviceMemory* pMemory);
typedef VkResult (*PFN_vkBeginCommandBuffer)(VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo* pBeginInfo);
typedef VkResult (*PFN_vkBindBufferMemory)(VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset);
typedef VkResult (*PFN_vkBindImageMemory)(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset);
typedef VkResult (*PFN_vkBindImageMemory2)(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos);
typedef VkResult (*PFN_vkBindImageMemory2KHR)(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos);
typedef void (*PFN_vkCmdCopyImageToBuffer)(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy* pRegions);
typedef void (*PFN_vkCmdPipelineBarrier)(VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers);
typedef VkResult (*PFN_vkCreateBuffer)(VkDevice device, const VkBufferCreateInfo* pCreateInfo, const void *pAllocator, VkBuffer* pBuffer);
typedef VkResult (*PFN_vkCreateCommandPool)(VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo, const void *pAllocator, VkCommandPool* pCommandPool);
typedef VkResult (*PFN_vkCreateDebugReportCallbackEXT)(VkInstance instance, const VkDebugReportCallbackCreateInfoEXT* pCreateInfo, const void *pAllocator, VkDebugReportCallbackEXT* pCallback);
typedef VkResult (*PFN_vkCreateDebugUtilsMessengerEXT)(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo, const void *pAllocator, VkDebugUtilsMessengerEXT* pMessenger);
typedef VkResult (*PFN_vkCreateDevice)(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo, const void *pAllocator, VkDevice* pDevice);
typedef VkResult (*PFN_vkCreateFence)(VkDevice device, const VkFenceCreateInfo* pCreateInfo, const void *pAllocator, VkFence* pFence);
typedef VkResult (*PFN_vkCreateImage)(VkDevice device, const VkImageCreateInfo* pCreateInfo, const void *pAllocator, VkImage* pImage);
typedef VkResult (*PFN_vkCreateInstance)(const VkInstanceCreateInfo* pCreateInfo, const void *pAllocator, VkInstance* pInstance);
typedef VkResult (*PFN_vkCreateSwapchainKHR)(VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo, const void *pAllocator, VkSwapchainKHR* pSwapchain);
typedef void (*PFN_vkDestroyBuffer)(VkDevice device, VkBuffer buffer, const void *pAllocator);
typedef void (*PFN_vkDestroyCommandPool)(VkDevice device, VkCommandPool commandPool, const void *pAllocator);
typedef void (*PFN_vkDestroyDebugReportCallbackEXT)(VkInstance instance, VkDebugReportCallbackEXT callback, const void *pAllocator);
typedef void (*PFN_vkDestroyDebugUtilsMessengerEXT)(VkInstance instance, VkDebugUtilsMessengerEXT messenger, const void *pAllocator);
typedef void (*PFN_vkDestroyDevice)(VkDevice device, const void *pAllocator);
typedef void (*PFN_vkDestroyFence)(VkDevice device, VkFence fence, const void *pAllocator);
typedef void (*PFN_vkDestroyImage)(VkDevice device, VkImage image, const void *pAllocator);
typedef void (*PFN_vkDestroyInstance)(VkInstance instance, const void *pAllocator);
typedef void (*PFN_vkDestroySurfaceKHR)(VkInstance instance, VkSurfaceKHR surface, const void *pAllocator);
typedef void (*PFN_vkDestroySwapchainKHR)(VkDevice device, VkSwapchainKHR swapchain, const void *pAllocator);
typedef VkResult (*PFN_vkEndCommandBuffer)(VkCommandBuffer commandBuffer);
typedef VkResult (*PFN_vkEnumerateDeviceExtensionProperties)(VkPhysicalDevice physicalDevice, const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties);
typedef VkResult (*PFN_vkEnumerateInstanceExtensionProperties)(const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties);
typedef void (*PFN_vkFreeMemory)(VkDevice device, VkDeviceMemory memory, const void *pAllocator);
typedef void (*PFN_vkGetBufferMemoryRequirements)(VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements);
typedef void (*PFN_vkGetDeviceQueue)(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue* pQueue);
typedef void (*PFN_vkGetDeviceQueue2)(VkDevice device, const VkDeviceQueueInfo2* pQueueInfo, VkQueue* pQueue);
typedef void (*PFN_vkGetImageMemoryRequirements)(VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements);
typedef VkResult (*PFN_vkGetMemoryHostPointerPropertiesEXT)(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, const void* pHostPointer, VkMemoryHostPointerPropertiesEXT* pMemoryHostPointerProperties);
typedef void (*PFN_vkGetPhysicalDeviceFeatures2)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures);
typedef void (*PFN_vkGetPhysicalDeviceFeatures2KHR)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures);
typedef void (*PFN_vkGetPhysicalDeviceFormatProperties)(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties);
typedef void (*PFN_vkGetPhysicalDeviceMemoryProperties)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties);
typedef void (*PFN_vkGetPhysicalDeviceProperties)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties);
typedef void (*PFN_vkGetPhysicalDeviceProperties2)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties);
typedef void (*PFN_vkGetPhysicalDeviceQueueFamilyProperties)(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties);
typedef VkResult (*PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* pSurfaceCapabilities);
typedef VkResult (*PFN_vkGetPhysicalDeviceSurfaceFormatsKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pSurfaceFormatCount, VkSurfaceFormatKHR* pSurfaceFormats);
typedef VkResult (*PFN_vkGetPhysicalDeviceSurfacePresentModesKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes);
typedef VkResult (*PFN_vkGetPhysicalDeviceSurfaceSupportKHR)(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32* pSupported);
typedef VkResult (*PFN_vkGetSwapchainImagesKHR)(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages);
typedef VkResult (*PFN_vkInvalidateMappedMemoryRanges)(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges);
typedef VkResult (*PFN_vkMapMemory)(VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void** ppData);
typedef VkResult (*PFN_vkMapMemory2KHR)(VkDevice device, const VkMemoryMapInfoKHR* pMemoryMapInfo, void** ppData);
typedef VkResult (*PFN_vkQueueBindSparse)(VkQueue queue, uint32_t bindInfoCount, const VkBindSparseInfo* pBindInfo, VkFence fence);
typedef VkResult (*PFN_vkQueuePresentKHR)(VkQueue queue, const VkPresentInfoKHR* pPresentInfo);
typedef VkResult (*PFN_vkQueueSubmit)(VkQueue queue, uint32_t submitCount, const VkSubmitInfo* pSubmits, VkFence fence);
typedef VkResult (*PFN_vkQueueSubmit2)(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence);
typedef VkResult (*PFN_vkQueueSubmit2KHR)(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence);
typedef VkResult (*PFN_vkQueueWaitIdle)(VkQueue queue);
typedef VkResult (*PFN_vkResetFences)(VkDevice device, uint32_t fenceCount, const VkFence* pFences);
typedef void (*PFN_vkUnmapMemory)(VkDevice device, VkDeviceMemory memory);
typedef VkResult (*PFN_vkWaitForFences)(VkDevice device, uint32_t fenceCount, const VkFence* pFences, VkBool32 waitAll, uint64_t timeout);
typedef VkResult (*PFN_vkWaitForPresentKHR)(VkDevice device, VkSwapchainKHR swapchain, uint64_t presentId, uint64_t timeout);

enum { C_vkCreateInstance, C_vkDestroyInstance, C_vkEnumeratePhysicalDevices, C_vkGetPhysicalDeviceFeatures, C_vkGetPhysicalDeviceFormatProperties, C_vkGetPhysicalDeviceImageFormatProperties, C_vkGetPhysicalDeviceProperties, C_vkGetPhysicalDeviceQueueFamilyProperties, C_vkGetPhysicalDeviceMemoryProperties, C_vkGetInstanceProcAddr, C_vkGetDeviceProcAddr, C_vkCreateDevice, C_vkDestroyDevice, C_vkEnumerateInstanceExtensionProperties, C_vkEnumerateDeviceExtensionProperties, C_vkEnumerateInstanceLayerProperties, C_vkEnumerateDeviceLayerProperties, C_vkGetDeviceQueue, C_vkQueueSubmit, C_vkQueueWaitIdle, C_vkDeviceWaitIdle, C_vkAllocateMemory, C_vkFreeMemory, C_vkMapMemory, C_vkUnmapMemory, C_vkFlushMappedMemoryRanges, C_vkInvalidateMappedMemoryRanges, C_vkGetDeviceMemoryCommitment, C_vkBindBufferMemory, C_vkBindImageMemory, C_vkGetBufferMemoryRequirements, C_vkGetImageMemoryRequirements, C_vkGetImageSparseMemoryRequirements, C_vkGetPhysicalDeviceSparseImageFormatProperties, C_vkQueueBindSparse, C_vkCreateFence, C_vkDestroyFence, C_vkResetFences, C_vkGetFenceStatus, C_vkWaitForFences, C_vkCreateSemaphore, C_vkDestroySemaphore, C_vkCreateEvent, C_vkDestroyEvent, C_vkGetEventStatus, C_vkSetEvent, C_vkResetEvent, C_vkCreateQueryPool, C_vkDestroyQueryPool, C_vkGetQueryPoolResults, C_vkCreateBuffer, C_vkDestroyBuffer, C_vkCreateBufferView, C_vkDestroyBufferView, C_vkCreateImage, C_vkDestroyImage, C_vkGetImageSubresourceLayout, C_vkCreateImageView, C_vkDestroyImageView, C_vkCreateShaderModule, C_vkDestroyShaderModule, C_vkCreatePipelineCache, C_vkDestroyPipelineCache, C_vkGetPipelineCacheData, C_vkMergePipelineCaches, C_vkCreateGraphicsPipelines, C_vkCreateComputePipelines, C_vkDestroyPipeline, C_vkCreatePipelineLayout, C_vkDestroyPipelineLayout, C_vkCreateSampler, C_vkDestroySampler, C_vkCreateDescriptorSetLayout, C_vkDestroyDescriptorSetLayout, C_vkCreateDescriptorPool, C_vkDestroyDescriptorPool, C_vkResetDescriptorPool, C_vkAllocateDescriptorSets, C_vkFreeDescriptorSets, C_vkUpdateDescriptorSets, C_vkCreateFramebuffer, C_vkDestroyFramebuffer, C_vkCreateRenderPass, C_vkDestroyRenderPass, C_vkGetRenderAreaGranularity, C_vkCreateCommandPool, C_vkDestroyCommandPool, C_vkResetCommandPool, C_vkAllocateCommandBuffers, C_vkFreeCommandBuffers, C_vkBeginCommandBuffer, C_vkEndCommandBuffer, C_vkResetCommandBuffer, C_vkCmdBindPipeline, C_vkCmdSetViewport, C_vkCmdSetScissor, C_vkCmdSetLineWidth, C_vkCmdSetDepthBias, C_vkCmdSetBlendConstants, C_vkCmdSetDepthBounds, C_vkCmdSetStencilCompareMask, C_vkCmdSetStencilWriteMask, C_vkCmdSetStencilReference, C_vkCmdBindDescriptorSets, C_vkCmdBindIndexBuffer, C_vkCmdBindVertexBuffers, C_vkCmdDraw, C_vkCmdDrawIndexed, C_vkCmdDrawIndirect, C_vkCmdDrawIndexedIndirect, C_vkCmdDispatch, C_vkCmdDispatchIndirect, C_vkCmdCopyBuffer, C_vkCmdCopyImage, C_vkCmdBlitImage, C_vkCmdCopyBufferToImage, C_vkCmdCopyImageToBuffer, C_vkCmdUpdateBuffer, C_vkCmdFillBuffer, C_vkCmdClearColorImage, C_vkCmdClearDepthStencilImage, C_vkCmdClearAttachments, C_vkCmdResolveImage, C_vkCmdSetEvent, C_vkCmdResetEvent, C_vkCmdWaitEvents, C_vkCmdPipelineBarrier, C_vkCmdBeginQuery, C_vkCmdEndQuery, C_vkCmdResetQueryPool, C_vkCmdWriteTimestamp, C_vkCmdCopyQueryPoolResults, C_vkCmdPushConstants, C_vkCmdBeginRenderPass, C_vkCmdNextSubpass, C_vkCmdEndRenderPass, C_vkCmdExecuteCommands, C_vkEnumerateInstanceVersion, C_vkBindBufferMemory2, C_vkBindImageMemory2, C_vkGetDeviceGroupPeerMemoryFeatures, C_vkCmdSetDeviceMask, C_vkCmdDispatchBase, C_vkEnumeratePhysicalDeviceGroups, C_vkGetImageMemoryRequirements2, C_vkGetBufferMemoryRequirements2, C_vkGetImageSparseMemoryRequirements2, C_vkGetPhysicalDeviceFeatures2, C_vkGetPhysicalDeviceProperties2, C_vkGetPhysicalDeviceFormatProperties2, C_vkGetPhysicalDeviceImageFormatProperties2, C_vkGetPhysicalDeviceQueueFamilyProperties2, C_vkGetPhysicalDeviceMemoryProperties2, C_vkGetPhysicalDeviceSparseImageFormatProperties2, C_vkTrimCommandPool, C_vkGetDeviceQueue2, C_vkCreateSamplerYcbcrConversion, C_vkDestroySamplerYcbcrConversion, C_vkCreateDescriptorUpdateTemplate, C_vkDestroyDescriptorUpdateTemplate, C_vkUpdateDescriptorSetWithTemplate, C_vkGetPhysicalDeviceExternalBufferProperties, C_vkGetPhysicalDeviceExternalFenceProperties, C_vkGetPhysicalDeviceExternalSemaphoreProperties, C_vkGetDescriptorSetLayoutSupport, C_vkCmdDrawIndirectCount, C_vkCmdDrawIndexedIndirectCount, C_vkCreateRenderPass2, C_vkCmdBeginRenderPass2, C_vkCmdNextSubpass2, C_vkCmdEndRenderPass2, C_vkResetQueryPool, C_vkGetSemaphoreCounterValue, C_vkWaitSemaphores, C_vkSignalSemaphore, C_vkGetBufferDeviceAddress, C_vkGetBufferOpaqueCaptureAddress, C_vkGetDeviceMemoryOpaqueCaptureAddress, C_vkGetPhysicalDeviceToolProperties, C_vkCreatePrivateDataSlot, C_vkDestroyPrivateDataSlot, C_vkSetPrivateData, C_vkGetPrivateData, C_vkCmdSetEvent2, C_vkCmdResetEvent2, C_vkCmdWaitEvents2, C_vkCmdPipelineBarrier2, C_vkCmdWriteTimestamp2, C_vkQueueSubmit2, C_vkCmdCopyBuffer2, C_vkCmdCopyImage2, C_vkCmdCopyBufferToImage2, C_vkCmdCopyImageToBuffer2, C_vkCmdBlitImage2, C_vkCmdResolveImage2, C_vkCmdBeginRendering, C_vkCmdEndRendering, C_vkCmdSetCullMode, C_vkCmdSetFrontFace, C_vkCmdSetPrimitiveTopology, C_vkCmdSetViewportWithCount, C_vkCmdSetScissorWithCount, C_vkCmdBindVertexBuffers2, C_vkCmdSetDepthTestEnable, C_vkCmdSetDepthWriteEnable, C_vkCmdSetDepthCompareOp, C_vkCmdSetDepthBoundsTestEnable, C_vkCmdSetStencilTestEnable, C_vkCmdSetStencilOp, C_vkCmdSetRasterizerDiscardEnable, C_vkCmdSetDepthBiasEnable, C_vkCmdSetPrimitiveRestartEnable, C_vkGetDeviceBufferMemoryRequirements, C_vkGetDeviceImageMemoryRequirements, C_vkGetDeviceImageSparseMemoryRequirements, C_vkDestroySurfaceKHR, C_vkGetPhysicalDeviceSurfaceSupportKHR, C_vkGetPhysicalDeviceSurfaceCapabilitiesKHR, C_vkGetPhysicalDeviceSurfaceFormatsKHR, C_vkGetPhysicalDeviceSurfacePresentModesKHR, C_vkCreateSwapchainKHR, C_vkDestroySwapchainKHR, C_vkGetSwapchainImagesKHR, C_vkAcquireNextImageKHR, C_vkQueuePresentKHR, C_vkGetDeviceGroupPresentCapabilitiesKHR, C_vkGetDeviceGroupSurfacePresentModesKHR, C_vkGetPhysicalDevicePresentRectanglesKHR, C_vkAcquireNextImage2KHR, C_vkGetPhysicalDeviceDisplayPropertiesKHR, C_vkGetPhysicalDeviceDisplayPlanePropertiesKHR, C_vkGetDisplayPlaneSupportedDisplaysKHR, C_vkGetDisplayModePropertiesKHR, C_vkCreateDisplayModeKHR, C_vkGetDisplayPlaneCapabilitiesKHR, C_vkCreateWin32SurfaceKHR, C_vkGetPhysicalDeviceWin32PresentationSupportKHR, C_vkCreateDebugReportCallbackEXT, C_vkDestroyDebugReportCallbackEXT, C_vkDebugReportMessageEXT, C_vkDebugMarkerSetObjectTagEXT, C_vkDebugMarkerSetObjectNameEXT, C_vkCmdDebugMarkerBeginEXT, C_vkCmdDebugMarkerEndEXT, C_vkCmdDebugMarkerInsertEXT, C_vkGetPhysicalDeviceVideoCapabilitiesKHR, C_vkGetPhysicalDeviceVideoFormatPropertiesKHR, C_vkCreateVideoSessionKHR, C_vkDestroyVideoSessionKHR, C_vkGetVideoSessionMemoryRequirementsKHR, C_vkBindVideoSessionMemoryKHR, C_vkCreateVideoSessionParametersKHR, C_vkUpdateVideoSessionParametersKHR, C_vkDestroyVideoSessionParametersKHR, C_vkCmdBeginVideoCodingKHR, C_vkCmdEndVideoCodingKHR, C_vkCmdControlVideoCodingKHR, C_vkCmdDecodeVideoKHR, C_vkCmdBindTransformFeedbackBuffersEXT, C_vkCmdBeginTransformFeedbackEXT, C_vkCmdEndTransformFeedbackEXT, C_vkCmdBeginQueryIndexedEXT, C_vkCmdEndQueryIndexedEXT, C_vkCmdDrawIndirectByteCountEXT, C_vkCreateCuModuleNVX, C_vkCreateCuFunctionNVX, C_vkDestroyCuModuleNVX, C_vkDestroyCuFunctionNVX, C_vkCmdCuLaunchKernelNVX, C_vkGetImageViewHandleNVX, C_vkGetImageViewAddressNVX, C_vkCmdDrawIndirectCountAMD, C_vkCmdDrawIndexedIndirectCountAMD, C_vkGetShaderInfoAMD, C_vkCmdBeginRenderingKHR, C_vkCmdEndRenderingKHR, C_vkGetPhysicalDeviceExternalImageFormatPropertiesNV, C_vkGetPhysicalDeviceFeatures2KHR, C_vkGetPhysicalDeviceProperties2KHR, C_vkGetPhysicalDeviceFormatProperties2KHR, C_vkGetPhysicalDeviceImageFormatProperties2KHR, C_vkGetPhysicalDeviceQueueFamilyProperties2KHR, C_vkGetPhysicalDeviceMemoryProperties2KHR, C_vkGetPhysicalDeviceSparseImageFormatProperties2KHR, C_vkGetDeviceGroupPeerMemoryFeaturesKHR, C_vkCmdSetDeviceMaskKHR, C_vkCmdDispatchBaseKHR, C_vkTrimCommandPoolKHR, C_vkEnumeratePhysicalDeviceGroupsKHR, C_vkGetPhysicalDeviceExternalBufferPropertiesKHR, C_vkGetMemoryFdKHR, C_vkGetMemoryFdPropertiesKHR, C_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR, C_vkImportSemaphoreWin32HandleKHR, C_vkImportSemaphoreFdKHR, C_vkGetSemaphoreFdKHR, C_vkCmdPushDescriptorSetKHR, C_vkCmdPushDescriptorSetWithTemplateKHR, C_vkCmdBeginConditionalRenderingEXT, C_vkCmdEndConditionalRenderingEXT, C_vkCreateDescriptorUpdateTemplateKHR, C_vkDestroyDescriptorUpdateTemplateKHR, C_vkUpdateDescriptorSetWithTemplateKHR, C_vkCmdSetViewportWScalingNV, C_vkReleaseDisplayEXT, C_vkDisplayPowerControlEXT, C_vkRegisterDeviceEventEXT, C_vkRegisterDisplayEventEXT, C_vkCmdSetDiscardRectangleEXT, C_vkCmdSetDiscardRectangleEnableEXT, C_vkCmdSetDiscardRectangleModeEXT, C_vkCreateRenderPass2KHR, C_vkCmdBeginRenderPass2KHR, C_vkCmdNextSubpass2KHR, C_vkCmdEndRenderPass2KHR, C_vkGetPhysicalDeviceExternalFencePropertiesKHR, C_vkImportFenceWin32HandleKHR, C_vkImportFenceFdKHR, C_vkGetFenceFdKHR, C_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR, C_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR, C_vkAcquireProfilingLockKHR, C_vkReleaseProfilingLockKHR, C_vkGetPhysicalDeviceSurfaceCapabilities2KHR, C_vkGetPhysicalDeviceSurfaceFormats2KHR, C_vkGetPhysicalDeviceDisplayProperties2KHR, C_vkGetPhysicalDeviceDisplayPlaneProperties2KHR, C_vkGetDisplayModeProperties2KHR, C_vkGetDisplayPlaneCapabilities2KHR, C_vkSetDebugUtilsObjectNameEXT, C_vkSetDebugUtilsObjectTagEXT, C_vkQueueBeginDebugUtilsLabelEXT, C_vkQueueEndDebugUtilsLabelEXT, C_vkQueueInsertDebugUtilsLabelEXT, C_vkCmdBeginDebugUtilsLabelEXT, C_vkCmdEndDebugUtilsLabelEXT, C_vkCmdInsertDebugUtilsLabelEXT, C_vkCreateDebugUtilsMessengerEXT, C_vkDestroyDebugUtilsMessengerEXT, C_vkSubmitDebugUtilsMessageEXT, C_vkCmdSetSampleLocationsEXT, C_vkGetPhysicalDeviceMultisamplePropertiesEXT, C_vkGetImageMemoryRequirements2KHR, C_vkGetBufferMemoryRequirements2KHR, C_vkGetImageSparseMemoryRequirements2KHR, C_vkCreateAccelerationStructureKHR, C_vkDestroyAccelerationStructureKHR, C_vkCmdBuildAccelerationStructuresKHR, C_vkCmdBuildAccelerationStructuresIndirectKHR, C_vkBuildAccelerationStructuresKHR, C_vkCopyAccelerationStructureKHR, C_vkCopyAccelerationStructureToMemoryKHR, C_vkCopyMemoryToAccelerationStructureKHR, C_vkWriteAccelerationStructuresPropertiesKHR, C_vkCmdCopyAccelerationStructureKHR, C_vkCmdCopyAccelerationStructureToMemoryKHR, C_vkCmdCopyMemoryToAccelerationStructureKHR, C_vkGetAccelerationStructureDeviceAddressKHR, C_vkCmdWriteAccelerationStructuresPropertiesKHR, C_vkGetDeviceAccelerationStructureCompatibilityKHR, C_vkGetAccelerationStructureBuildSizesKHR, C_vkCmdTraceRaysKHR, C_vkCreateRayTracingPipelinesKHR, C_vkGetRayTracingShaderGroupHandlesKHR, C_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR, C_vkCmdTraceRaysIndirectKHR, C_vkGetRayTracingShaderGroupStackSizeKHR, C_vkCmdSetRayTracingPipelineStackSizeKHR, C_vkCreateSamplerYcbcrConversionKHR, C_vkDestroySamplerYcbcrConversionKHR, C_vkBindBufferMemory2KHR, C_vkBindImageMemory2KHR, C_vkGetImageDrmFormatModifierPropertiesEXT, C_vkCreateValidationCacheEXT, C_vkDestroyValidationCacheEXT, C_vkMergeValidationCachesEXT, C_vkGetValidationCacheDataEXT, C_vkCmdBindShadingRateImageNV, C_vkCmdSetViewportShadingRatePaletteNV, C_vkCmdSetCoarseSampleOrderNV, C_vkCreateAccelerationStructureNV, C_vkDestroyAccelerationStructureNV, C_vkGetAccelerationStructureMemoryRequirementsNV, C_vkBindAccelerationStructureMemoryNV, C_vkCmdBuildAccelerationStructureNV, C_vkCmdCopyAccelerationStructureNV, C_vkCmdTraceRaysNV, C_vkCreateRayTracingPipelinesNV, C_vkGetRayTracingShaderGroupHandlesNV, C_vkGetAccelerationStructureHandleNV, C_vkCmdWriteAccelerationStructuresPropertiesNV, C_vkCompileDeferredNV, C_vkGetDescriptorSetLayoutSupportKHR, C_vkCmdDrawIndirectCountKHR, C_vkCmdDrawIndexedIndirectCountKHR, C_vkGetMemoryHostPointerPropertiesEXT, C_vkCmdWriteBufferMarkerAMD, C_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT, C_vkGetCalibratedTimestampsEXT, C_vkCmdDrawMeshTasksNV, C_vkCmdDrawMeshTasksIndirectNV, C_vkCmdDrawMeshTasksIndirectCountNV, C_vkCmdSetExclusiveScissorEnableNV, C_vkCmdSetExclusiveScissorNV, C_vkCmdSetCheckpointNV, C_vkGetQueueCheckpointDataNV, C_vkGetSemaphoreCounterValueKHR, C_vkWaitSemaphoresKHR, C_vkSignalSemaphoreKHR, C_vkInitializePerformanceApiINTEL, C_vkUninitializePerformanceApiINTEL, C_vkCmdSetPerformanceMarkerINTEL, C_vkCmdSetPerformanceStreamMarkerINTEL, C_vkCmdSetPerformanceOverrideINTEL, C_vkAcquirePerformanceConfigurationINTEL, C_vkReleasePerformanceConfigurationINTEL, C_vkQueueSetPerformanceConfigurationINTEL, C_vkGetPerformanceParameterINTEL, C_vkGetPhysicalDeviceFragmentShadingRatesKHR, C_vkCmdSetFragmentShadingRateKHR, C_vkGetBufferDeviceAddressEXT, C_vkGetPhysicalDeviceToolPropertiesEXT, C_vkWaitForPresentKHR, C_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV, C_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV, C_vkGetBufferDeviceAddressKHR, C_vkGetBufferOpaqueCaptureAddressKHR, C_vkGetDeviceMemoryOpaqueCaptureAddressKHR, C_vkCmdSetLineStippleEXT, C_vkResetQueryPoolEXT, C_vkCmdSetCullModeEXT, C_vkCmdSetFrontFaceEXT, C_vkCmdSetPrimitiveTopologyEXT, C_vkCmdSetViewportWithCountEXT, C_vkCmdSetScissorWithCountEXT, C_vkCmdBindVertexBuffers2EXT, C_vkCmdSetDepthTestEnableEXT, C_vkCmdSetDepthWriteEnableEXT, C_vkCmdSetDepthCompareOpEXT, C_vkCmdSetDepthBoundsTestEnableEXT, C_vkCmdSetStencilTestEnableEXT, C_vkCmdSetStencilOpEXT, C_vkCreateDeferredOperationKHR, C_vkDestroyDeferredOperationKHR, C_vkGetDeferredOperationMaxConcurrencyKHR, C_vkGetDeferredOperationResultKHR, C_vkDeferredOperationJoinKHR, C_vkGetPipelineExecutablePropertiesKHR, C_vkGetPipelineExecutableStatisticsKHR, C_vkGetPipelineExecutableInternalRepresentationsKHR, C_vkCopyMemoryToImageEXT, C_vkCopyImageToMemoryEXT, C_vkCopyImageToImageEXT, C_vkTransitionImageLayoutEXT, C_vkGetImageSubresourceLayout2EXT, C_vkMapMemory2KHR, C_vkUnmapMemory2KHR, C_vkGetGeneratedCommandsMemoryRequirementsNV, C_vkCmdPreprocessGeneratedCommandsNV, C_vkCmdExecuteGeneratedCommandsNV, C_vkCmdBindPipelineShaderGroupNV, C_vkCreateIndirectCommandsLayoutNV, C_vkDestroyIndirectCommandsLayoutNV, C_vkCmdSetDepthBias2EXT, C_vkAcquireDrmDisplayEXT, C_vkGetDrmDisplayEXT, C_vkCreatePrivateDataSlotEXT, C_vkDestroyPrivateDataSlotEXT, C_vkSetPrivateDataEXT, C_vkGetPrivateDataEXT, C_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR, C_vkGetEncodedVideoSessionParametersKHR, C_vkCmdEncodeVideoKHR, C_vkCmdSetEvent2KHR, C_vkCmdResetEvent2KHR, C_vkCmdWaitEvents2KHR, C_vkCmdPipelineBarrier2KHR, C_vkCmdWriteTimestamp2KHR, C_vkQueueSubmit2KHR, C_vkCmdWriteBufferMarker2AMD, C_vkGetQueueCheckpointData2NV, C_vkGetDescriptorSetLayoutSizeEXT, C_vkGetDescriptorSetLayoutBindingOffsetEXT, C_vkGetDescriptorEXT, C_vkCmdBindDescriptorBuffersEXT, C_vkCmdSetDescriptorBufferOffsetsEXT, C_vkCmdBindDescriptorBufferEmbeddedSamplersEXT, C_vkGetBufferOpaqueCaptureDescriptorDataEXT, C_vkGetImageOpaqueCaptureDescriptorDataEXT, C_vkGetImageViewOpaqueCaptureDescriptorDataEXT, C_vkGetSamplerOpaqueCaptureDescriptorDataEXT, C_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT, C_vkCmdSetFragmentShadingRateEnumNV, C_vkCmdDrawMeshTasksEXT, C_vkCmdDrawMeshTasksIndirectEXT, C_vkCmdDrawMeshTasksIndirectCountEXT, C_vkCmdCopyBuffer2KHR, C_vkCmdCopyImage2KHR, C_vkCmdCopyBufferToImage2KHR, C_vkCmdCopyImageToBuffer2KHR, C_vkCmdBlitImage2KHR, C_vkCmdResolveImage2KHR, C_vkGetDeviceFaultInfoEXT, C_vkAcquireWinrtDisplayNV, C_vkGetWinrtDisplayNV, C_vkCmdSetVertexInputEXT, C_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI, C_vkCmdSubpassShadingHUAWEI, C_vkCmdBindInvocationMaskHUAWEI, C_vkGetMemoryRemoteAddressNV, C_vkGetPipelinePropertiesEXT, C_vkCmdSetPatchControlPointsEXT, C_vkCmdSetRasterizerDiscardEnableEXT, C_vkCmdSetDepthBiasEnableEXT, C_vkCmdSetLogicOpEXT, C_vkCmdSetPrimitiveRestartEnableEXT, C_vkCmdSetColorWriteEnableEXT, C_vkCmdTraceRaysIndirect2KHR, C_vkCmdDrawMultiEXT, C_vkCmdDrawMultiIndexedEXT, C_vkCreateMicromapEXT, C_vkDestroyMicromapEXT, C_vkCmdBuildMicromapsEXT, C_vkBuildMicromapsEXT, C_vkCopyMicromapEXT, C_vkCopyMicromapToMemoryEXT, C_vkCopyMemoryToMicromapEXT, C_vkWriteMicromapsPropertiesEXT, C_vkCmdCopyMicromapEXT, C_vkCmdCopyMicromapToMemoryEXT, C_vkCmdCopyMemoryToMicromapEXT, C_vkCmdWriteMicromapsPropertiesEXT, C_vkGetDeviceMicromapCompatibilityEXT, C_vkGetMicromapBuildSizesEXT, C_vkCmdDrawClusterHUAWEI, C_vkCmdDrawClusterIndirectHUAWEI, C_vkSetDeviceMemoryPriorityEXT, C_vkGetDeviceBufferMemoryRequirementsKHR, C_vkGetDeviceImageMemoryRequirementsKHR, C_vkGetDeviceImageSparseMemoryRequirementsKHR, C_vkGetDescriptorSetLayoutHostMappingInfoVALVE, C_vkGetDescriptorSetHostMappingVALVE, C_vkCmdCopyMemoryIndirectNV, C_vkCmdCopyMemoryToImageIndirectNV, C_vkCmdDecompressMemoryNV, C_vkCmdDecompressMemoryIndirectCountNV, C_vkGetPipelineIndirectMemoryRequirementsNV, C_vkCmdUpdatePipelineIndirectBufferNV, C_vkGetPipelineIndirectDeviceAddressNV, C_vkCmdSetTessellationDomainOriginEXT, C_vkCmdSetDepthClampEnableEXT, C_vkCmdSetPolygonModeEXT, C_vkCmdSetRasterizationSamplesEXT, C_vkCmdSetSampleMaskEXT, C_vkCmdSetAlphaToCoverageEnableEXT, C_vkCmdSetAlphaToOneEnableEXT, C_vkCmdSetLogicOpEnableEXT, C_vkCmdSetColorBlendEnableEXT, C_vkCmdSetColorBlendEquationEXT, C_vkCmdSetColorWriteMaskEXT, C_vkCmdSetRasterizationStreamEXT, C_vkCmdSetConservativeRasterizationModeEXT, C_vkCmdSetExtraPrimitiveOverestimationSizeEXT, C_vkCmdSetDepthClipEnableEXT, C_vkCmdSetSampleLocationsEnableEXT, C_vkCmdSetColorBlendAdvancedEXT, C_vkCmdSetProvokingVertexModeEXT, C_vkCmdSetLineRasterizationModeEXT, C_vkCmdSetLineStippleEnableEXT, C_vkCmdSetDepthClipNegativeOneToOneEXT, C_vkCmdSetViewportWScalingEnableNV, C_vkCmdSetViewportSwizzleNV, C_vkCmdSetCoverageToColorEnableNV, C_vkCmdSetCoverageToColorLocationNV, C_vkCmdSetCoverageModulationModeNV, C_vkCmdSetCoverageModulationTableEnableNV, C_vkCmdSetCoverageModulationTableNV, C_vkCmdSetShadingRateImageEnableNV, C_vkCmdSetRepresentativeFragmentTestEnableNV, C_vkCmdSetCoverageReductionModeNV, C_vkGetShaderModuleIdentifierEXT, C_vkGetShaderModuleCreateInfoIdentifierEXT, C_vkGetPhysicalDeviceOpticalFlowImageFormatsNV, C_vkCreateOpticalFlowSessionNV, C_vkDestroyOpticalFlowSessionNV, C_vkBindOpticalFlowSessionImageNV, C_vkCmdOpticalFlowExecuteNV, C_vkCmdBindIndexBuffer2KHR, C_vkGetRenderingAreaGranularityKHR, C_vkGetDeviceImageSubresourceLayoutKHR, C_vkGetImageSubresourceLayout2KHR, C_vkCreateShadersEXT, C_vkDestroyShaderEXT, C_vkGetShaderBinaryDataEXT, C_vkCmdBindShadersEXT, C_vkGetFramebufferTilePropertiesQCOM, C_vkGetDynamicRenderingTilePropertiesQCOM, C_vkQueueNotifyOutOfBandNV, C_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR, C_vkCmdSetAttachmentFeedbackLoopEnableEXT, C_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR, C_vkGetCalibratedTimestampsKHR, C_vkCmdBindDescriptorSets2KHR, C_vkCmdPushConstants2KHR, C_vkCmdPushDescriptorSet2KHR, C_vkCmdPushDescriptorSetWithTemplate2KHR, C_vkCmdSetDescriptorBufferOffsets2EXT, C_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT, C_vkMapMemory2, C_vkUnmapMemory2, C_vkCmdBindIndexBuffer2, C_vkGetRenderingAreaGranularity, C_vkGetDeviceImageSubresourceLayout, C_vkGetImageSubresourceLayout2, C_vkCmdPushDescriptorSet, C_vkCmdPushDescriptorSetWithTemplate, C_vkCmdBindDescriptorSets2, C_vkCmdPushConstants2, C_vkCmdPushDescriptorSet2, C_vkCmdPushDescriptorSetWithTemplate2, C_vkCopyMemoryToImage, C_vkCopyImageToMemory, C_vkCopyImageToImage, C_vkTransitionImageLayout, C_vkCmdSetLineStipple, C_vkCmdSetLineStippleKHR, C_COUNT };
// cấp: 0 không cần gì, 1 instance, 2 device
static const struct { const char *name; u8 level; } vk_cmd[C_COUNT] = {
    { "vkCreateInstance", 0 },
    { "vkDestroyInstance", 1 },
    { "vkEnumeratePhysicalDevices", 1 },
    { "vkGetPhysicalDeviceFeatures", 1 },
    { "vkGetPhysicalDeviceFormatProperties", 1 },
    { "vkGetPhysicalDeviceImageFormatProperties", 1 },
    { "vkGetPhysicalDeviceProperties", 1 },
    { "vkGetPhysicalDeviceQueueFamilyProperties", 1 },
    { "vkGetPhysicalDeviceMemoryProperties", 1 },
    { "vkGetInstanceProcAddr", 0 },
    { "vkGetDeviceProcAddr", 2 },
    { "vkCreateDevice", 1 },
    { "vkDestroyDevice", 2 },
    { "vkEnumerateInstanceExtensionProperties", 0 },
    { "vkEnumerateDeviceExtensionProperties", 1 },
    { "vkEnumerateInstanceLayerProperties", 0 },
    { "vkEnumerateDeviceLayerProperties", 1 },
    { "vkGetDeviceQueue", 2 },
    { "vkQueueSubmit", 2 },
    { "vkQueueWaitIdle", 2 },
    { "vkDeviceWaitIdle", 2 },
    { "vkAllocateMemory", 2 },
    { "vkFreeMemory", 2 },
    { "vkMapMemory", 2 },
    { "vkUnmapMemory", 2 },
    { "vkFlushMappedMemoryRanges", 2 },
    { "vkInvalidateMappedMemoryRanges", 2 },
    { "vkGetDeviceMemoryCommitment", 2 },
    { "vkBindBufferMemory", 2 },
    { "vkBindImageMemory", 2 },
    { "vkGetBufferMemoryRequirements", 2 },
    { "vkGetImageMemoryRequirements", 2 },
    { "vkGetImageSparseMemoryRequirements", 2 },
    { "vkGetPhysicalDeviceSparseImageFormatProperties", 1 },
    { "vkQueueBindSparse", 2 },
    { "vkCreateFence", 2 },
    { "vkDestroyFence", 2 },
    { "vkResetFences", 2 },
    { "vkGetFenceStatus", 2 },
    { "vkWaitForFences", 2 },
    { "vkCreateSemaphore", 2 },
    { "vkDestroySemaphore", 2 },
    { "vkCreateEvent", 2 },
    { "vkDestroyEvent", 2 },
    { "vkGetEventStatus", 2 },
    { "vkSetEvent", 2 },
    { "vkResetEvent", 2 },
    { "vkCreateQueryPool", 2 },
    { "vkDestroyQueryPool", 2 },
    { "vkGetQueryPoolResults", 2 },
    { "vkCreateBuffer", 2 },
    { "vkDestroyBuffer", 2 },
    { "vkCreateBufferView", 2 },
    { "vkDestroyBufferView", 2 },
    { "vkCreateImage", 2 },
    { "vkDestroyImage", 2 },
    { "vkGetImageSubresourceLayout", 2 },
    { "vkCreateImageView", 2 },
    { "vkDestroyImageView", 2 },
    { "vkCreateShaderModule", 2 },
    { "vkDestroyShaderModule", 2 },
    { "vkCreatePipelineCache", 2 },
    { "vkDestroyPipelineCache", 2 },
    { "vkGetPipelineCacheData", 2 },
    { "vkMergePipelineCaches", 2 },
    { "vkCreateGraphicsPipelines", 2 },
    { "vkCreateComputePipelines", 2 },
    { "vkDestroyPipeline", 2 },
    { "vkCreatePipelineLayout", 2 },
    { "vkDestroyPipelineLayout", 2 },
    { "vkCreateSampler", 2 },
    { "vkDestroySampler", 2 },
    { "vkCreateDescriptorSetLayout", 2 },
    { "vkDestroyDescriptorSetLayout", 2 },
    { "vkCreateDescriptorPool", 2 },
    { "vkDestroyDescriptorPool", 2 },
    { "vkResetDescriptorPool", 2 },
    { "vkAllocateDescriptorSets", 2 },
    { "vkFreeDescriptorSets", 2 },
    { "vkUpdateDescriptorSets", 2 },
    { "vkCreateFramebuffer", 2 },
    { "vkDestroyFramebuffer", 2 },
    { "vkCreateRenderPass", 2 },
    { "vkDestroyRenderPass", 2 },
    { "vkGetRenderAreaGranularity", 2 },
    { "vkCreateCommandPool", 2 },
    { "vkDestroyCommandPool", 2 },
    { "vkResetCommandPool", 2 },
    { "vkAllocateCommandBuffers", 2 },
    { "vkFreeCommandBuffers", 2 },
    { "vkBeginCommandBuffer", 2 },
    { "vkEndCommandBuffer", 2 },
    { "vkResetCommandBuffer", 2 },
    { "vkCmdBindPipeline", 2 },
    { "vkCmdSetViewport", 2 },
    { "vkCmdSetScissor", 2 },
    { "vkCmdSetLineWidth", 2 },
    { "vkCmdSetDepthBias", 2 },
    { "vkCmdSetBlendConstants", 2 },
    { "vkCmdSetDepthBounds", 2 },
    { "vkCmdSetStencilCompareMask", 2 },
    { "vkCmdSetStencilWriteMask", 2 },
    { "vkCmdSetStencilReference", 2 },
    { "vkCmdBindDescriptorSets", 2 },
    { "vkCmdBindIndexBuffer", 2 },
    { "vkCmdBindVertexBuffers", 2 },
    { "vkCmdDraw", 2 },
    { "vkCmdDrawIndexed", 2 },
    { "vkCmdDrawIndirect", 2 },
    { "vkCmdDrawIndexedIndirect", 2 },
    { "vkCmdDispatch", 2 },
    { "vkCmdDispatchIndirect", 2 },
    { "vkCmdCopyBuffer", 2 },
    { "vkCmdCopyImage", 2 },
    { "vkCmdBlitImage", 2 },
    { "vkCmdCopyBufferToImage", 2 },
    { "vkCmdCopyImageToBuffer", 2 },
    { "vkCmdUpdateBuffer", 2 },
    { "vkCmdFillBuffer", 2 },
    { "vkCmdClearColorImage", 2 },
    { "vkCmdClearDepthStencilImage", 2 },
    { "vkCmdClearAttachments", 2 },
    { "vkCmdResolveImage", 2 },
    { "vkCmdSetEvent", 2 },
    { "vkCmdResetEvent", 2 },
    { "vkCmdWaitEvents", 2 },
    { "vkCmdPipelineBarrier", 2 },
    { "vkCmdBeginQuery", 2 },
    { "vkCmdEndQuery", 2 },
    { "vkCmdResetQueryPool", 2 },
    { "vkCmdWriteTimestamp", 2 },
    { "vkCmdCopyQueryPoolResults", 2 },
    { "vkCmdPushConstants", 2 },
    { "vkCmdBeginRenderPass", 2 },
    { "vkCmdNextSubpass", 2 },
    { "vkCmdEndRenderPass", 2 },
    { "vkCmdExecuteCommands", 2 },
    { "vkEnumerateInstanceVersion", 0 },
    { "vkBindBufferMemory2", 2 },
    { "vkBindImageMemory2", 2 },
    { "vkGetDeviceGroupPeerMemoryFeatures", 2 },
    { "vkCmdSetDeviceMask", 2 },
    { "vkCmdDispatchBase", 2 },
    { "vkEnumeratePhysicalDeviceGroups", 1 },
    { "vkGetImageMemoryRequirements2", 2 },
    { "vkGetBufferMemoryRequirements2", 2 },
    { "vkGetImageSparseMemoryRequirements2", 2 },
    { "vkGetPhysicalDeviceFeatures2", 1 },
    { "vkGetPhysicalDeviceProperties2", 1 },
    { "vkGetPhysicalDeviceFormatProperties2", 1 },
    { "vkGetPhysicalDeviceImageFormatProperties2", 1 },
    { "vkGetPhysicalDeviceQueueFamilyProperties2", 1 },
    { "vkGetPhysicalDeviceMemoryProperties2", 1 },
    { "vkGetPhysicalDeviceSparseImageFormatProperties2", 1 },
    { "vkTrimCommandPool", 2 },
    { "vkGetDeviceQueue2", 2 },
    { "vkCreateSamplerYcbcrConversion", 2 },
    { "vkDestroySamplerYcbcrConversion", 2 },
    { "vkCreateDescriptorUpdateTemplate", 2 },
    { "vkDestroyDescriptorUpdateTemplate", 2 },
    { "vkUpdateDescriptorSetWithTemplate", 2 },
    { "vkGetPhysicalDeviceExternalBufferProperties", 1 },
    { "vkGetPhysicalDeviceExternalFenceProperties", 1 },
    { "vkGetPhysicalDeviceExternalSemaphoreProperties", 1 },
    { "vkGetDescriptorSetLayoutSupport", 2 },
    { "vkCmdDrawIndirectCount", 2 },
    { "vkCmdDrawIndexedIndirectCount", 2 },
    { "vkCreateRenderPass2", 2 },
    { "vkCmdBeginRenderPass2", 2 },
    { "vkCmdNextSubpass2", 2 },
    { "vkCmdEndRenderPass2", 2 },
    { "vkResetQueryPool", 2 },
    { "vkGetSemaphoreCounterValue", 2 },
    { "vkWaitSemaphores", 2 },
    { "vkSignalSemaphore", 2 },
    { "vkGetBufferDeviceAddress", 2 },
    { "vkGetBufferOpaqueCaptureAddress", 2 },
    { "vkGetDeviceMemoryOpaqueCaptureAddress", 2 },
    { "vkGetPhysicalDeviceToolProperties", 1 },
    { "vkCreatePrivateDataSlot", 2 },
    { "vkDestroyPrivateDataSlot", 2 },
    { "vkSetPrivateData", 2 },
    { "vkGetPrivateData", 2 },
    { "vkCmdSetEvent2", 2 },
    { "vkCmdResetEvent2", 2 },
    { "vkCmdWaitEvents2", 2 },
    { "vkCmdPipelineBarrier2", 2 },
    { "vkCmdWriteTimestamp2", 2 },
    { "vkQueueSubmit2", 2 },
    { "vkCmdCopyBuffer2", 2 },
    { "vkCmdCopyImage2", 2 },
    { "vkCmdCopyBufferToImage2", 2 },
    { "vkCmdCopyImageToBuffer2", 2 },
    { "vkCmdBlitImage2", 2 },
    { "vkCmdResolveImage2", 2 },
    { "vkCmdBeginRendering", 2 },
    { "vkCmdEndRendering", 2 },
    { "vkCmdSetCullMode", 2 },
    { "vkCmdSetFrontFace", 2 },
    { "vkCmdSetPrimitiveTopology", 2 },
    { "vkCmdSetViewportWithCount", 2 },
    { "vkCmdSetScissorWithCount", 2 },
    { "vkCmdBindVertexBuffers2", 2 },
    { "vkCmdSetDepthTestEnable", 2 },
    { "vkCmdSetDepthWriteEnable", 2 },
    { "vkCmdSetDepthCompareOp", 2 },
    { "vkCmdSetDepthBoundsTestEnable", 2 },
    { "vkCmdSetStencilTestEnable", 2 },
    { "vkCmdSetStencilOp", 2 },
    { "vkCmdSetRasterizerDiscardEnable", 2 },
    { "vkCmdSetDepthBiasEnable", 2 },
    { "vkCmdSetPrimitiveRestartEnable", 2 },
    { "vkGetDeviceBufferMemoryRequirements", 2 },
    { "vkGetDeviceImageMemoryRequirements", 2 },
    { "vkGetDeviceImageSparseMemoryRequirements", 2 },
    { "vkDestroySurfaceKHR", 1 },
    { "vkGetPhysicalDeviceSurfaceSupportKHR", 1 },
    { "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", 1 },
    { "vkGetPhysicalDeviceSurfaceFormatsKHR", 1 },
    { "vkGetPhysicalDeviceSurfacePresentModesKHR", 1 },
    { "vkCreateSwapchainKHR", 2 },
    { "vkDestroySwapchainKHR", 2 },
    { "vkGetSwapchainImagesKHR", 2 },
    { "vkAcquireNextImageKHR", 2 },
    { "vkQueuePresentKHR", 2 },
    { "vkGetDeviceGroupPresentCapabilitiesKHR", 2 },
    { "vkGetDeviceGroupSurfacePresentModesKHR", 2 },
    { "vkGetPhysicalDevicePresentRectanglesKHR", 1 },
    { "vkAcquireNextImage2KHR", 2 },
    { "vkGetPhysicalDeviceDisplayPropertiesKHR", 1 },
    { "vkGetPhysicalDeviceDisplayPlanePropertiesKHR", 1 },
    { "vkGetDisplayPlaneSupportedDisplaysKHR", 1 },
    { "vkGetDisplayModePropertiesKHR", 1 },
    { "vkCreateDisplayModeKHR", 1 },
    { "vkGetDisplayPlaneCapabilitiesKHR", 1 },
    { "vkCreateWin32SurfaceKHR", 1 },
    { "vkGetPhysicalDeviceWin32PresentationSupportKHR", 1 },
    { "vkCreateDebugReportCallbackEXT", 1 },
    { "vkDestroyDebugReportCallbackEXT", 1 },
    { "vkDebugReportMessageEXT", 1 },
    { "vkDebugMarkerSetObjectTagEXT", 2 },
    { "vkDebugMarkerSetObjectNameEXT", 2 },
    { "vkCmdDebugMarkerBeginEXT", 2 },
    { "vkCmdDebugMarkerEndEXT", 2 },
    { "vkCmdDebugMarkerInsertEXT", 2 },
    { "vkGetPhysicalDeviceVideoCapabilitiesKHR", 1 },
    { "vkGetPhysicalDeviceVideoFormatPropertiesKHR", 1 },
    { "vkCreateVideoSessionKHR", 2 },
    { "vkDestroyVideoSessionKHR", 2 },
    { "vkGetVideoSessionMemoryRequirementsKHR", 2 },
    { "vkBindVideoSessionMemoryKHR", 2 },
    { "vkCreateVideoSessionParametersKHR", 2 },
    { "vkUpdateVideoSessionParametersKHR", 2 },
    { "vkDestroyVideoSessionParametersKHR", 2 },
    { "vkCmdBeginVideoCodingKHR", 2 },
    { "vkCmdEndVideoCodingKHR", 2 },
    { "vkCmdControlVideoCodingKHR", 2 },
    { "vkCmdDecodeVideoKHR", 2 },
    { "vkCmdBindTransformFeedbackBuffersEXT", 2 },
    { "vkCmdBeginTransformFeedbackEXT", 2 },
    { "vkCmdEndTransformFeedbackEXT", 2 },
    { "vkCmdBeginQueryIndexedEXT", 2 },
    { "vkCmdEndQueryIndexedEXT", 2 },
    { "vkCmdDrawIndirectByteCountEXT", 2 },
    { "vkCreateCuModuleNVX", 2 },
    { "vkCreateCuFunctionNVX", 2 },
    { "vkDestroyCuModuleNVX", 2 },
    { "vkDestroyCuFunctionNVX", 2 },
    { "vkCmdCuLaunchKernelNVX", 2 },
    { "vkGetImageViewHandleNVX", 2 },
    { "vkGetImageViewAddressNVX", 2 },
    { "vkCmdDrawIndirectCountAMD", 2 },
    { "vkCmdDrawIndexedIndirectCountAMD", 2 },
    { "vkGetShaderInfoAMD", 2 },
    { "vkCmdBeginRenderingKHR", 2 },
    { "vkCmdEndRenderingKHR", 2 },
    { "vkGetPhysicalDeviceExternalImageFormatPropertiesNV", 1 },
    { "vkGetPhysicalDeviceFeatures2KHR", 1 },
    { "vkGetPhysicalDeviceProperties2KHR", 1 },
    { "vkGetPhysicalDeviceFormatProperties2KHR", 1 },
    { "vkGetPhysicalDeviceImageFormatProperties2KHR", 1 },
    { "vkGetPhysicalDeviceQueueFamilyProperties2KHR", 1 },
    { "vkGetPhysicalDeviceMemoryProperties2KHR", 1 },
    { "vkGetPhysicalDeviceSparseImageFormatProperties2KHR", 1 },
    { "vkGetDeviceGroupPeerMemoryFeaturesKHR", 2 },
    { "vkCmdSetDeviceMaskKHR", 2 },
    { "vkCmdDispatchBaseKHR", 2 },
    { "vkTrimCommandPoolKHR", 2 },
    { "vkEnumeratePhysicalDeviceGroupsKHR", 1 },
    { "vkGetPhysicalDeviceExternalBufferPropertiesKHR", 1 },
    { "vkGetMemoryFdKHR", 2 },
    { "vkGetMemoryFdPropertiesKHR", 2 },
    { "vkGetPhysicalDeviceExternalSemaphorePropertiesKHR", 1 },
    { "vkImportSemaphoreWin32HandleKHR", 2 },
    { "vkImportSemaphoreFdKHR", 2 },
    { "vkGetSemaphoreFdKHR", 2 },
    { "vkCmdPushDescriptorSetKHR", 2 },
    { "vkCmdPushDescriptorSetWithTemplateKHR", 2 },
    { "vkCmdBeginConditionalRenderingEXT", 2 },
    { "vkCmdEndConditionalRenderingEXT", 2 },
    { "vkCreateDescriptorUpdateTemplateKHR", 2 },
    { "vkDestroyDescriptorUpdateTemplateKHR", 2 },
    { "vkUpdateDescriptorSetWithTemplateKHR", 2 },
    { "vkCmdSetViewportWScalingNV", 2 },
    { "vkReleaseDisplayEXT", 1 },
    { "vkDisplayPowerControlEXT", 2 },
    { "vkRegisterDeviceEventEXT", 2 },
    { "vkRegisterDisplayEventEXT", 2 },
    { "vkCmdSetDiscardRectangleEXT", 2 },
    { "vkCmdSetDiscardRectangleEnableEXT", 2 },
    { "vkCmdSetDiscardRectangleModeEXT", 2 },
    { "vkCreateRenderPass2KHR", 2 },
    { "vkCmdBeginRenderPass2KHR", 2 },
    { "vkCmdNextSubpass2KHR", 2 },
    { "vkCmdEndRenderPass2KHR", 2 },
    { "vkGetPhysicalDeviceExternalFencePropertiesKHR", 1 },
    { "vkImportFenceWin32HandleKHR", 2 },
    { "vkImportFenceFdKHR", 2 },
    { "vkGetFenceFdKHR", 2 },
    { "vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR", 1 },
    { "vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR", 1 },
    { "vkAcquireProfilingLockKHR", 2 },
    { "vkReleaseProfilingLockKHR", 2 },
    { "vkGetPhysicalDeviceSurfaceCapabilities2KHR", 1 },
    { "vkGetPhysicalDeviceSurfaceFormats2KHR", 1 },
    { "vkGetPhysicalDeviceDisplayProperties2KHR", 1 },
    { "vkGetPhysicalDeviceDisplayPlaneProperties2KHR", 1 },
    { "vkGetDisplayModeProperties2KHR", 1 },
    { "vkGetDisplayPlaneCapabilities2KHR", 1 },
    { "vkSetDebugUtilsObjectNameEXT", 2 },
    { "vkSetDebugUtilsObjectTagEXT", 2 },
    { "vkQueueBeginDebugUtilsLabelEXT", 2 },
    { "vkQueueEndDebugUtilsLabelEXT", 2 },
    { "vkQueueInsertDebugUtilsLabelEXT", 2 },
    { "vkCmdBeginDebugUtilsLabelEXT", 2 },
    { "vkCmdEndDebugUtilsLabelEXT", 2 },
    { "vkCmdInsertDebugUtilsLabelEXT", 2 },
    { "vkCreateDebugUtilsMessengerEXT", 1 },
    { "vkDestroyDebugUtilsMessengerEXT", 1 },
    { "vkSubmitDebugUtilsMessageEXT", 1 },
    { "vkCmdSetSampleLocationsEXT", 2 },
    { "vkGetPhysicalDeviceMultisamplePropertiesEXT", 1 },
    { "vkGetImageMemoryRequirements2KHR", 2 },
    { "vkGetBufferMemoryRequirements2KHR", 2 },
    { "vkGetImageSparseMemoryRequirements2KHR", 2 },
    { "vkCreateAccelerationStructureKHR", 2 },
    { "vkDestroyAccelerationStructureKHR", 2 },
    { "vkCmdBuildAccelerationStructuresKHR", 2 },
    { "vkCmdBuildAccelerationStructuresIndirectKHR", 2 },
    { "vkBuildAccelerationStructuresKHR", 2 },
    { "vkCopyAccelerationStructureKHR", 2 },
    { "vkCopyAccelerationStructureToMemoryKHR", 2 },
    { "vkCopyMemoryToAccelerationStructureKHR", 2 },
    { "vkWriteAccelerationStructuresPropertiesKHR", 2 },
    { "vkCmdCopyAccelerationStructureKHR", 2 },
    { "vkCmdCopyAccelerationStructureToMemoryKHR", 2 },
    { "vkCmdCopyMemoryToAccelerationStructureKHR", 2 },
    { "vkGetAccelerationStructureDeviceAddressKHR", 2 },
    { "vkCmdWriteAccelerationStructuresPropertiesKHR", 2 },
    { "vkGetDeviceAccelerationStructureCompatibilityKHR", 2 },
    { "vkGetAccelerationStructureBuildSizesKHR", 2 },
    { "vkCmdTraceRaysKHR", 2 },
    { "vkCreateRayTracingPipelinesKHR", 2 },
    { "vkGetRayTracingShaderGroupHandlesKHR", 2 },
    { "vkGetRayTracingCaptureReplayShaderGroupHandlesKHR", 2 },
    { "vkCmdTraceRaysIndirectKHR", 2 },
    { "vkGetRayTracingShaderGroupStackSizeKHR", 2 },
    { "vkCmdSetRayTracingPipelineStackSizeKHR", 2 },
    { "vkCreateSamplerYcbcrConversionKHR", 2 },
    { "vkDestroySamplerYcbcrConversionKHR", 2 },
    { "vkBindBufferMemory2KHR", 2 },
    { "vkBindImageMemory2KHR", 2 },
    { "vkGetImageDrmFormatModifierPropertiesEXT", 2 },
    { "vkCreateValidationCacheEXT", 2 },
    { "vkDestroyValidationCacheEXT", 2 },
    { "vkMergeValidationCachesEXT", 2 },
    { "vkGetValidationCacheDataEXT", 2 },
    { "vkCmdBindShadingRateImageNV", 2 },
    { "vkCmdSetViewportShadingRatePaletteNV", 2 },
    { "vkCmdSetCoarseSampleOrderNV", 2 },
    { "vkCreateAccelerationStructureNV", 2 },
    { "vkDestroyAccelerationStructureNV", 2 },
    { "vkGetAccelerationStructureMemoryRequirementsNV", 2 },
    { "vkBindAccelerationStructureMemoryNV", 2 },
    { "vkCmdBuildAccelerationStructureNV", 2 },
    { "vkCmdCopyAccelerationStructureNV", 2 },
    { "vkCmdTraceRaysNV", 2 },
    { "vkCreateRayTracingPipelinesNV", 2 },
    { "vkGetRayTracingShaderGroupHandlesNV", 2 },
    { "vkGetAccelerationStructureHandleNV", 2 },
    { "vkCmdWriteAccelerationStructuresPropertiesNV", 2 },
    { "vkCompileDeferredNV", 2 },
    { "vkGetDescriptorSetLayoutSupportKHR", 2 },
    { "vkCmdDrawIndirectCountKHR", 2 },
    { "vkCmdDrawIndexedIndirectCountKHR", 2 },
    { "vkGetMemoryHostPointerPropertiesEXT", 2 },
    { "vkCmdWriteBufferMarkerAMD", 2 },
    { "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT", 1 },
    { "vkGetCalibratedTimestampsEXT", 2 },
    { "vkCmdDrawMeshTasksNV", 2 },
    { "vkCmdDrawMeshTasksIndirectNV", 2 },
    { "vkCmdDrawMeshTasksIndirectCountNV", 2 },
    { "vkCmdSetExclusiveScissorEnableNV", 2 },
    { "vkCmdSetExclusiveScissorNV", 2 },
    { "vkCmdSetCheckpointNV", 2 },
    { "vkGetQueueCheckpointDataNV", 2 },
    { "vkGetSemaphoreCounterValueKHR", 2 },
    { "vkWaitSemaphoresKHR", 2 },
    { "vkSignalSemaphoreKHR", 2 },
    { "vkInitializePerformanceApiINTEL", 2 },
    { "vkUninitializePerformanceApiINTEL", 2 },
    { "vkCmdSetPerformanceMarkerINTEL", 2 },
    { "vkCmdSetPerformanceStreamMarkerINTEL", 2 },
    { "vkCmdSetPerformanceOverrideINTEL", 2 },
    { "vkAcquirePerformanceConfigurationINTEL", 2 },
    { "vkReleasePerformanceConfigurationINTEL", 2 },
    { "vkQueueSetPerformanceConfigurationINTEL", 2 },
    { "vkGetPerformanceParameterINTEL", 2 },
    { "vkGetPhysicalDeviceFragmentShadingRatesKHR", 1 },
    { "vkCmdSetFragmentShadingRateKHR", 2 },
    { "vkGetBufferDeviceAddressEXT", 2 },
    { "vkGetPhysicalDeviceToolPropertiesEXT", 1 },
    { "vkWaitForPresentKHR", 2 },
    { "vkGetPhysicalDeviceCooperativeMatrixPropertiesNV", 1 },
    { "vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV", 1 },
    { "vkGetBufferDeviceAddressKHR", 2 },
    { "vkGetBufferOpaqueCaptureAddressKHR", 2 },
    { "vkGetDeviceMemoryOpaqueCaptureAddressKHR", 2 },
    { "vkCmdSetLineStippleEXT", 2 },
    { "vkResetQueryPoolEXT", 2 },
    { "vkCmdSetCullModeEXT", 2 },
    { "vkCmdSetFrontFaceEXT", 2 },
    { "vkCmdSetPrimitiveTopologyEXT", 2 },
    { "vkCmdSetViewportWithCountEXT", 2 },
    { "vkCmdSetScissorWithCountEXT", 2 },
    { "vkCmdBindVertexBuffers2EXT", 2 },
    { "vkCmdSetDepthTestEnableEXT", 2 },
    { "vkCmdSetDepthWriteEnableEXT", 2 },
    { "vkCmdSetDepthCompareOpEXT", 2 },
    { "vkCmdSetDepthBoundsTestEnableEXT", 2 },
    { "vkCmdSetStencilTestEnableEXT", 2 },
    { "vkCmdSetStencilOpEXT", 2 },
    { "vkCreateDeferredOperationKHR", 2 },
    { "vkDestroyDeferredOperationKHR", 2 },
    { "vkGetDeferredOperationMaxConcurrencyKHR", 2 },
    { "vkGetDeferredOperationResultKHR", 2 },
    { "vkDeferredOperationJoinKHR", 2 },
    { "vkGetPipelineExecutablePropertiesKHR", 2 },
    { "vkGetPipelineExecutableStatisticsKHR", 2 },
    { "vkGetPipelineExecutableInternalRepresentationsKHR", 2 },
    { "vkCopyMemoryToImageEXT", 2 },
    { "vkCopyImageToMemoryEXT", 2 },
    { "vkCopyImageToImageEXT", 2 },
    { "vkTransitionImageLayoutEXT", 2 },
    { "vkGetImageSubresourceLayout2EXT", 2 },
    { "vkMapMemory2KHR", 2 },
    { "vkUnmapMemory2KHR", 2 },
    { "vkGetGeneratedCommandsMemoryRequirementsNV", 2 },
    { "vkCmdPreprocessGeneratedCommandsNV", 2 },
    { "vkCmdExecuteGeneratedCommandsNV", 2 },
    { "vkCmdBindPipelineShaderGroupNV", 2 },
    { "vkCreateIndirectCommandsLayoutNV", 2 },
    { "vkDestroyIndirectCommandsLayoutNV", 2 },
    { "vkCmdSetDepthBias2EXT", 2 },
    { "vkAcquireDrmDisplayEXT", 1 },
    { "vkGetDrmDisplayEXT", 1 },
    { "vkCreatePrivateDataSlotEXT", 2 },
    { "vkDestroyPrivateDataSlotEXT", 2 },
    { "vkSetPrivateDataEXT", 2 },
    { "vkGetPrivateDataEXT", 2 },
    { "vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR", 1 },
    { "vkGetEncodedVideoSessionParametersKHR", 2 },
    { "vkCmdEncodeVideoKHR", 2 },
    { "vkCmdSetEvent2KHR", 2 },
    { "vkCmdResetEvent2KHR", 2 },
    { "vkCmdWaitEvents2KHR", 2 },
    { "vkCmdPipelineBarrier2KHR", 2 },
    { "vkCmdWriteTimestamp2KHR", 2 },
    { "vkQueueSubmit2KHR", 2 },
    { "vkCmdWriteBufferMarker2AMD", 2 },
    { "vkGetQueueCheckpointData2NV", 2 },
    { "vkGetDescriptorSetLayoutSizeEXT", 2 },
    { "vkGetDescriptorSetLayoutBindingOffsetEXT", 2 },
    { "vkGetDescriptorEXT", 2 },
    { "vkCmdBindDescriptorBuffersEXT", 2 },
    { "vkCmdSetDescriptorBufferOffsetsEXT", 2 },
    { "vkCmdBindDescriptorBufferEmbeddedSamplersEXT", 2 },
    { "vkGetBufferOpaqueCaptureDescriptorDataEXT", 2 },
    { "vkGetImageOpaqueCaptureDescriptorDataEXT", 2 },
    { "vkGetImageViewOpaqueCaptureDescriptorDataEXT", 2 },
    { "vkGetSamplerOpaqueCaptureDescriptorDataEXT", 2 },
    { "vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT", 2 },
    { "vkCmdSetFragmentShadingRateEnumNV", 2 },
    { "vkCmdDrawMeshTasksEXT", 2 },
    { "vkCmdDrawMeshTasksIndirectEXT", 2 },
    { "vkCmdDrawMeshTasksIndirectCountEXT", 2 },
    { "vkCmdCopyBuffer2KHR", 2 },
    { "vkCmdCopyImage2KHR", 2 },
    { "vkCmdCopyBufferToImage2KHR", 2 },
    { "vkCmdCopyImageToBuffer2KHR", 2 },
    { "vkCmdBlitImage2KHR", 2 },
    { "vkCmdResolveImage2KHR", 2 },
    { "vkGetDeviceFaultInfoEXT", 2 },
    { "vkAcquireWinrtDisplayNV", 1 },
    { "vkGetWinrtDisplayNV", 1 },
    { "vkCmdSetVertexInputEXT", 2 },
    { "vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI", 2 },
    { "vkCmdSubpassShadingHUAWEI", 2 },
    { "vkCmdBindInvocationMaskHUAWEI", 2 },
    { "vkGetMemoryRemoteAddressNV", 2 },
    { "vkGetPipelinePropertiesEXT", 2 },
    { "vkCmdSetPatchControlPointsEXT", 2 },
    { "vkCmdSetRasterizerDiscardEnableEXT", 2 },
    { "vkCmdSetDepthBiasEnableEXT", 2 },
    { "vkCmdSetLogicOpEXT", 2 },
    { "vkCmdSetPrimitiveRestartEnableEXT", 2 },
    { "vkCmdSetColorWriteEnableEXT", 2 },
    { "vkCmdTraceRaysIndirect2KHR", 2 },
    { "vkCmdDrawMultiEXT", 2 },
    { "vkCmdDrawMultiIndexedEXT", 2 },
    { "vkCreateMicromapEXT", 2 },
    { "vkDestroyMicromapEXT", 2 },
    { "vkCmdBuildMicromapsEXT", 2 },
    { "vkBuildMicromapsEXT", 2 },
    { "vkCopyMicromapEXT", 2 },
    { "vkCopyMicromapToMemoryEXT", 2 },
    { "vkCopyMemoryToMicromapEXT", 2 },
    { "vkWriteMicromapsPropertiesEXT", 2 },
    { "vkCmdCopyMicromapEXT", 2 },
    { "vkCmdCopyMicromapToMemoryEXT", 2 },
    { "vkCmdCopyMemoryToMicromapEXT", 2 },
    { "vkCmdWriteMicromapsPropertiesEXT", 2 },
    { "vkGetDeviceMicromapCompatibilityEXT", 2 },
    { "vkGetMicromapBuildSizesEXT", 2 },
    { "vkCmdDrawClusterHUAWEI", 2 },
    { "vkCmdDrawClusterIndirectHUAWEI", 2 },
    { "vkSetDeviceMemoryPriorityEXT", 2 },
    { "vkGetDeviceBufferMemoryRequirementsKHR", 2 },
    { "vkGetDeviceImageMemoryRequirementsKHR", 2 },
    { "vkGetDeviceImageSparseMemoryRequirementsKHR", 2 },
    { "vkGetDescriptorSetLayoutHostMappingInfoVALVE", 2 },
    { "vkGetDescriptorSetHostMappingVALVE", 2 },
    { "vkCmdCopyMemoryIndirectNV", 2 },
    { "vkCmdCopyMemoryToImageIndirectNV", 2 },
    { "vkCmdDecompressMemoryNV", 2 },
    { "vkCmdDecompressMemoryIndirectCountNV", 2 },
    { "vkGetPipelineIndirectMemoryRequirementsNV", 2 },
    { "vkCmdUpdatePipelineIndirectBufferNV", 2 },
    { "vkGetPipelineIndirectDeviceAddressNV", 2 },
    { "vkCmdSetTessellationDomainOriginEXT", 2 },
    { "vkCmdSetDepthClampEnableEXT", 2 },
    { "vkCmdSetPolygonModeEXT", 2 },
    { "vkCmdSetRasterizationSamplesEXT", 2 },
    { "vkCmdSetSampleMaskEXT", 2 },
    { "vkCmdSetAlphaToCoverageEnableEXT", 2 },
    { "vkCmdSetAlphaToOneEnableEXT", 2 },
    { "vkCmdSetLogicOpEnableEXT", 2 },
    { "vkCmdSetColorBlendEnableEXT", 2 },
    { "vkCmdSetColorBlendEquationEXT", 2 },
    { "vkCmdSetColorWriteMaskEXT", 2 },
    { "vkCmdSetRasterizationStreamEXT", 2 },
    { "vkCmdSetConservativeRasterizationModeEXT", 2 },
    { "vkCmdSetExtraPrimitiveOverestimationSizeEXT", 2 },
    { "vkCmdSetDepthClipEnableEXT", 2 },
    { "vkCmdSetSampleLocationsEnableEXT", 2 },
    { "vkCmdSetColorBlendAdvancedEXT", 2 },
    { "vkCmdSetProvokingVertexModeEXT", 2 },
    { "vkCmdSetLineRasterizationModeEXT", 2 },
    { "vkCmdSetLineStippleEnableEXT", 2 },
    { "vkCmdSetDepthClipNegativeOneToOneEXT", 2 },
    { "vkCmdSetViewportWScalingEnableNV", 2 },
    { "vkCmdSetViewportSwizzleNV", 2 },
    { "vkCmdSetCoverageToColorEnableNV", 2 },
    { "vkCmdSetCoverageToColorLocationNV", 2 },
    { "vkCmdSetCoverageModulationModeNV", 2 },
    { "vkCmdSetCoverageModulationTableEnableNV", 2 },
    { "vkCmdSetCoverageModulationTableNV", 2 },
    { "vkCmdSetShadingRateImageEnableNV", 2 },
    { "vkCmdSetRepresentativeFragmentTestEnableNV", 2 },
    { "vkCmdSetCoverageReductionModeNV", 2 },
    { "vkGetShaderModuleIdentifierEXT", 2 },
    { "vkGetShaderModuleCreateInfoIdentifierEXT", 2 },
    { "vkGetPhysicalDeviceOpticalFlowImageFormatsNV", 1 },
    { "vkCreateOpticalFlowSessionNV", 2 },
    { "vkDestroyOpticalFlowSessionNV", 2 },
    { "vkBindOpticalFlowSessionImageNV", 2 },
    { "vkCmdOpticalFlowExecuteNV", 2 },
    { "vkCmdBindIndexBuffer2KHR", 2 },
    { "vkGetRenderingAreaGranularityKHR", 2 },
    { "vkGetDeviceImageSubresourceLayoutKHR", 2 },
    { "vkGetImageSubresourceLayout2KHR", 2 },
    { "vkCreateShadersEXT", 2 },
    { "vkDestroyShaderEXT", 2 },
    { "vkGetShaderBinaryDataEXT", 2 },
    { "vkCmdBindShadersEXT", 2 },
    { "vkGetFramebufferTilePropertiesQCOM", 2 },
    { "vkGetDynamicRenderingTilePropertiesQCOM", 2 },
    { "vkQueueNotifyOutOfBandNV", 2 },
    { "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR", 1 },
    { "vkCmdSetAttachmentFeedbackLoopEnableEXT", 2 },
    { "vkGetPhysicalDeviceCalibrateableTimeDomainsKHR", 1 },
    { "vkGetCalibratedTimestampsKHR", 2 },
    { "vkCmdBindDescriptorSets2KHR", 2 },
    { "vkCmdPushConstants2KHR", 2 },
    { "vkCmdPushDescriptorSet2KHR", 2 },
    { "vkCmdPushDescriptorSetWithTemplate2KHR", 2 },
    { "vkCmdSetDescriptorBufferOffsets2EXT", 2 },
    { "vkCmdBindDescriptorBufferEmbeddedSamplers2EXT", 2 },
    { "vkMapMemory2", 2 },
    { "vkUnmapMemory2", 2 },
    { "vkCmdBindIndexBuffer2", 2 },
    { "vkGetRenderingAreaGranularity", 2 },
    { "vkGetDeviceImageSubresourceLayout", 2 },
    { "vkGetImageSubresourceLayout2", 2 },
    { "vkCmdPushDescriptorSet", 2 },
    { "vkCmdPushDescriptorSetWithTemplate", 2 },
    { "vkCmdBindDescriptorSets2", 2 },
    { "vkCmdPushConstants2", 2 },
    { "vkCmdPushDescriptorSet2", 2 },
    { "vkCmdPushDescriptorSetWithTemplate2", 2 },
    { "vkCopyMemoryToImage", 2 },
    { "vkCopyImageToMemory", 2 },
    { "vkCopyImageToImage", 2 },
    { "vkTransitionImageLayout", 2 },
    { "vkCmdSetLineStipple", 2 },
    { "vkCmdSetLineStippleKHR", 2 },
};
static void *_Atomic vk_fn[C_COUNT];
// phần mở rộng được phép báo cho chương trình
static const struct { const char *name; bool device; } vk_ext[] = {
    { "VK_AMD_buffer_marker", true },
    { "VK_AMD_device_coherent_memory", true },
    { "VK_AMD_draw_indirect_count", true },
    { "VK_AMD_gcn_shader", true },
    { "VK_AMD_gpu_shader_half_float", true },
    { "VK_AMD_gpu_shader_int16", true },
    { "VK_AMD_memory_overallocation_behavior", true },
    { "VK_AMD_mixed_attachment_samples", true },
    { "VK_AMD_negative_viewport_height", true },
    { "VK_AMD_pipeline_compiler_control", true },
    { "VK_AMD_rasterization_order", true },
    { "VK_AMD_shader_ballot", true },
    { "VK_AMD_shader_core_properties", true },
    { "VK_AMD_shader_core_properties2", true },
    { "VK_AMD_shader_early_and_late_fragment_tests", true },
    { "VK_AMD_shader_explicit_vertex_parameter", true },
    { "VK_AMD_shader_fragment_mask", true },
    { "VK_AMD_shader_image_load_store_lod", true },
    { "VK_AMD_shader_info", true },
    { "VK_AMD_shader_trinary_minmax", true },
    { "VK_AMD_texture_gather_bias_lod", true },
    { "VK_ARM_rasterization_order_attachment_access", true },
    { "VK_ARM_render_pass_striped", true },
    { "VK_ARM_scheduling_controls", true },
    { "VK_ARM_shader_core_builtins", true },
    { "VK_ARM_shader_core_properties", true },
    { "VK_EXT_4444_formats", true },
    { "VK_EXT_acquire_drm_display", false },
    { "VK_EXT_astc_decode_mode", true },
    { "VK_EXT_attachment_feedback_loop_dynamic_state", true },
    { "VK_EXT_attachment_feedback_loop_layout", true },
    { "VK_EXT_blend_operation_advanced", true },
    { "VK_EXT_border_color_swizzle", true },
    { "VK_EXT_buffer_device_address", true },
    { "VK_EXT_calibrated_timestamps", true },
    { "VK_EXT_color_write_enable", true },
    { "VK_EXT_conditional_rendering", true },
    { "VK_EXT_conservative_rasterization", true },
    { "VK_EXT_custom_border_color", true },
    { "VK_EXT_debug_marker", true },
    { "VK_EXT_debug_report", false },
    { "VK_EXT_debug_utils", false },
    { "VK_EXT_depth_bias_control", true },
    { "VK_EXT_depth_clamp_zero_one", true },
    { "VK_EXT_depth_clip_control", true },
    { "VK_EXT_depth_clip_enable", true },
    { "VK_EXT_depth_range_unrestricted", true },
    { "VK_EXT_descriptor_buffer", true },
    { "VK_EXT_descriptor_indexing", true },
    { "VK_EXT_device_address_binding_report", true },
    { "VK_EXT_device_fault", true },
    { "VK_EXT_direct_mode_display", false },
    { "VK_EXT_discard_rectangles", true },
    { "VK_EXT_dynamic_rendering_unused_attachments", true },
    { "VK_EXT_extended_dynamic_state", true },
    { "VK_EXT_extended_dynamic_state2", true },
    { "VK_EXT_extended_dynamic_state3", true },
    { "VK_EXT_external_memory_acquire_unmodified", true },
    { "VK_EXT_external_memory_host", true },
    { "VK_EXT_filter_cubic", true },
    { "VK_EXT_fragment_density_map", true },
    { "VK_EXT_fragment_density_map2", true },
    { "VK_EXT_fragment_shader_interlock", true },
    { "VK_EXT_frame_boundary", true },
    { "VK_EXT_global_priority", true },
    { "VK_EXT_global_priority_query", true },
    { "VK_EXT_graphics_pipeline_library", true },
    { "VK_EXT_host_image_copy", true },
    { "VK_EXT_host_query_reset", true },
    { "VK_EXT_image_2d_view_of_3d", true },
    { "VK_EXT_image_compression_control", true },
    { "VK_EXT_image_compression_control_swapchain", true },
    { "VK_EXT_image_robustness", true },
    { "VK_EXT_image_sliced_view_of_3d", true },
    { "VK_EXT_image_view_min_lod", true },
    { "VK_EXT_index_type_uint8", true },
    { "VK_EXT_inline_uniform_block", true },
    { "VK_EXT_legacy_dithering", true },
    { "VK_EXT_legacy_vertex_attributes", true },
    { "VK_EXT_line_rasterization", true },
    { "VK_EXT_load_store_op_none", true },
    { "VK_EXT_memory_budget", true },
    { "VK_EXT_memory_priority", true },
    { "VK_EXT_mesh_shader", true },
    { "VK_EXT_multi_draw", true },
    { "VK_EXT_multisampled_render_to_single_sampled", true },
    { "VK_EXT_mutable_descriptor_type", true },
    { "VK_EXT_nested_command_buffer", true },
    { "VK_EXT_non_seamless_cube_map", true },
    { "VK_EXT_opacity_micromap", true },
    { "VK_EXT_pageable_device_local_memory", true },
    { "VK_EXT_pci_bus_info", true },
    { "VK_EXT_pipeline_creation_cache_control", true },
    { "VK_EXT_pipeline_creation_feedback", true },
    { "VK_EXT_pipeline_library_group_handles", true },
    { "VK_EXT_pipeline_properties", true },
    { "VK_EXT_pipeline_protected_access", true },
    { "VK_EXT_pipeline_robustness", true },
    { "VK_EXT_post_depth_coverage", true },
    { "VK_EXT_primitive_topology_list_restart", true },
    { "VK_EXT_primitives_generated_query", true },
    { "VK_EXT_private_data", true },
    { "VK_EXT_provoking_vertex", true },
    { "VK_EXT_rasterization_order_attachment_access", true },
    { "VK_EXT_rgba10x6_formats", true },
    { "VK_EXT_robustness2", true },
    { "VK_EXT_sample_locations", true },
    { "VK_EXT_sampler_filter_minmax", true },
    { "VK_EXT_scalar_block_layout", true },
    { "VK_EXT_separate_stencil_usage", true },
    { "VK_EXT_shader_64bit_indexing", true },
    { "VK_EXT_shader_atomic_float", true },
    { "VK_EXT_shader_atomic_float2", true },
    { "VK_EXT_shader_demote_to_helper_invocation", true },
    { "VK_EXT_shader_float8", true },
    { "VK_EXT_shader_image_atomic_int64", true },
    { "VK_EXT_shader_module_identifier", true },
    { "VK_EXT_shader_object", true },
    { "VK_EXT_shader_replicated_composites", true },
    { "VK_EXT_shader_stencil_export", true },
    { "VK_EXT_shader_subgroup_ballot", true },
    { "VK_EXT_shader_subgroup_vote", true },
    { "VK_EXT_shader_tile_image", true },
    { "VK_EXT_shader_viewport_index_layer", true },
    { "VK_EXT_subgroup_size_control", true },
    { "VK_EXT_subpass_merge_feedback", true },
    { "VK_EXT_texel_buffer_alignment", true },
    { "VK_EXT_texture_compression_astc_hdr", true },
    { "VK_EXT_tooling_info", true },
    { "VK_EXT_transform_feedback", true },
    { "VK_EXT_validation_cache", true },
    { "VK_EXT_validation_features", false },
    { "VK_EXT_validation_flags", false },
    { "VK_EXT_vertex_attribute_divisor", true },
    { "VK_EXT_vertex_input_dynamic_state", true },
    { "VK_EXT_ycbcr_2plane_444_formats", true },
    { "VK_EXT_ycbcr_image_arrays", true },
    { "VK_GOOGLE_decorate_string", true },
    { "VK_GOOGLE_hlsl_functionality1", true },
    { "VK_GOOGLE_user_type", true },
    { "VK_HUAWEI_cluster_culling_shader", true },
    { "VK_HUAWEI_invocation_mask", true },
    { "VK_HUAWEI_subpass_shading", true },
    { "VK_IMG_filter_cubic", true },
    { "VK_IMG_format_pvrtc", true },
    { "VK_IMG_relaxed_line_rasterization", true },
    { "VK_INTEL_performance_query", true },
    { "VK_INTEL_shader_integer_functions2", true },
    { "VK_KHR_16bit_storage", true },
    { "VK_KHR_8bit_storage", true },
    { "VK_KHR_acceleration_structure", true },
    { "VK_KHR_bind_memory2", true },
    { "VK_KHR_buffer_device_address", true },
    { "VK_KHR_calibrated_timestamps", true },
    { "VK_KHR_compute_shader_derivatives", true },
    { "VK_KHR_cooperative_matrix", true },
    { "VK_KHR_copy_commands2", true },
    { "VK_KHR_create_renderpass2", true },
    { "VK_KHR_dedicated_allocation", true },
    { "VK_KHR_deferred_host_operations", true },
    { "VK_KHR_depth_clamp_zero_one", true },
    { "VK_KHR_depth_stencil_resolve", true },
    { "VK_KHR_descriptor_update_template", true },
    { "VK_KHR_device_group", true },
    { "VK_KHR_device_group_creation", false },
    { "VK_KHR_draw_indirect_count", true },
    { "VK_KHR_driver_properties", true },
    { "VK_KHR_dynamic_rendering", true },
    { "VK_KHR_external_fence", true },
    { "VK_KHR_external_fence_capabilities", false },
    { "VK_KHR_external_memory", true },
    { "VK_KHR_external_memory_capabilities", false },
    { "VK_KHR_external_semaphore", true },
    { "VK_KHR_external_semaphore_capabilities", false },
    { "VK_KHR_format_feature_flags2", true },
    { "VK_KHR_fragment_shader_barycentric", true },
    { "VK_KHR_fragment_shading_rate", true },
    { "VK_KHR_get_display_properties2", false },
    { "VK_KHR_get_memory_requirements2", true },
    { "VK_KHR_get_physical_device_properties2", false },
    { "VK_KHR_get_surface_capabilities2", false },
    { "VK_KHR_global_priority", true },
    { "VK_KHR_image_format_list", true },
    { "VK_KHR_imageless_framebuffer", true },
    { "VK_KHR_index_type_uint8", true },
    { "VK_KHR_line_rasterization", true },
    { "VK_KHR_load_store_op_none", true },
    { "VK_KHR_maintenance1", true },
    { "VK_KHR_maintenance2", true },
    { "VK_KHR_maintenance3", true },
    { "VK_KHR_maintenance4", true },
    { "VK_KHR_maintenance5", true },
    { "VK_KHR_maintenance6", true },
    { "VK_KHR_maintenance7", true },
    { "VK_KHR_maintenance8", true },
    { "VK_KHR_maintenance9", true },
    { "VK_KHR_map_memory2", true },
    { "VK_KHR_multiview", true },
    { "VK_KHR_performance_query", true },
    { "VK_KHR_pipeline_executable_properties", true },
    { "VK_KHR_pipeline_library", true },
    { "VK_KHR_push_descriptor", true },
    { "VK_KHR_ray_query", true },
    { "VK_KHR_ray_tracing_maintenance1", true },
    { "VK_KHR_ray_tracing_pipeline", true },
    { "VK_KHR_ray_tracing_position_fetch", true },
    { "VK_KHR_relaxed_block_layout", true },
    { "VK_KHR_robustness2", true },
    { "VK_KHR_sampler_mirror_clamp_to_edge", true },
    { "VK_KHR_sampler_ycbcr_conversion", true },
    { "VK_KHR_separate_depth_stencil_layouts", true },
    { "VK_KHR_shader_atomic_int64", true },
    { "VK_KHR_shader_bfloat16", true },
    { "VK_KHR_shader_clock", true },
    { "VK_KHR_shader_draw_parameters", true },
    { "VK_KHR_shader_expect_assume", true },
    { "VK_KHR_shader_float16_int8", true },
    { "VK_KHR_shader_float_controls", true },
    { "VK_KHR_shader_float_controls2", true },
    { "VK_KHR_shader_integer_dot_product", true },
    { "VK_KHR_shader_maximal_reconvergence", true },
    { "VK_KHR_shader_non_semantic_info", true },
    { "VK_KHR_shader_quad_control", true },
    { "VK_KHR_shader_relaxed_extended_instruction", true },
    { "VK_KHR_shader_subgroup_extended_types", true },
    { "VK_KHR_shader_subgroup_rotate", true },
    { "VK_KHR_shader_subgroup_uniform_control_flow", true },
    { "VK_KHR_shader_terminate_invocation", true },
    { "VK_KHR_spirv_1_4", true },
    { "VK_KHR_storage_buffer_storage_class", true },
    { "VK_KHR_surface", false },
    { "VK_KHR_swapchain", true },
    { "VK_KHR_swapchain_mutable_format", true },
    { "VK_KHR_synchronization2", true },
    { "VK_KHR_timeline_semaphore", true },
    { "VK_KHR_unified_image_layouts", true },
    { "VK_KHR_uniform_buffer_standard_layout", true },
    { "VK_KHR_variable_pointers", true },
    { "VK_KHR_vertex_attribute_divisor", true },
    { "VK_KHR_video_decode_h264", true },
    { "VK_KHR_video_decode_h265", true },
    { "VK_KHR_video_decode_queue", true },
    { "VK_KHR_video_encode_h264", true },
    { "VK_KHR_video_encode_h265", true },
    { "VK_KHR_video_encode_queue", true },
    { "VK_KHR_video_maintenance1", true },
    { "VK_KHR_video_queue", true },
    { "VK_KHR_vulkan_memory_model", true },
    { "VK_KHR_workgroup_memory_explicit_layout", true },
    { "VK_KHR_zero_initialize_workgroup_memory", true },
    { "VK_MSFT_layered_driver", true },
    { "VK_NVX_binary_import", true },
    { "VK_NVX_image_view_handle", true },
    { "VK_NVX_multiview_per_view_attributes", true },
    { "VK_NV_clip_space_w_scaling", true },
    { "VK_NV_compute_shader_derivatives", true },
    { "VK_NV_cooperative_matrix", true },
    { "VK_NV_copy_memory_indirect", true },
    { "VK_NV_corner_sampled_image", true },
    { "VK_NV_coverage_reduction_mode", true },
    { "VK_NV_dedicated_allocation", true },
    { "VK_NV_dedicated_allocation_image_aliasing", true },
    { "VK_NV_descriptor_pool_overallocation", true },
    { "VK_NV_device_diagnostic_checkpoints", true },
    { "VK_NV_device_diagnostics_config", true },
    { "VK_NV_device_generated_commands", true },
    { "VK_NV_device_generated_commands_compute", true },
    { "VK_NV_extended_sparse_address_space", true },
    { "VK_NV_external_memory", true },
    { "VK_NV_external_memory_capabilities", false },
    { "VK_NV_external_memory_rdma", true },
    { "VK_NV_fill_rectangle", true },
    { "VK_NV_fragment_coverage_to_color", true },
    { "VK_NV_fragment_shader_barycentric", true },
    { "VK_NV_fragment_shading_rate_enums", true },
    { "VK_NV_framebuffer_mixed_samples", true },
    { "VK_NV_geometry_shader_passthrough", true },
    { "VK_NV_glsl_shader", true },
    { "VK_NV_inherited_viewport_scissor", true },
    { "VK_NV_linear_color_attachment", true },
    { "VK_NV_low_latency", true },
    { "VK_NV_memory_decompression", true },
    { "VK_NV_mesh_shader", true },
    { "VK_NV_optical_flow", true },
    { "VK_NV_per_stage_descriptor_set", true },
    { "VK_NV_present_barrier", true },
    { "VK_NV_ray_tracing", true },
    { "VK_NV_ray_tracing_invocation_reorder", true },
    { "VK_NV_ray_tracing_motion_blur", true },
    { "VK_NV_representative_fragment_test", true },
    { "VK_NV_sample_mask_override_coverage", true },
    { "VK_NV_scissor_exclusive", true },
    { "VK_NV_shader_image_footprint", true },
    { "VK_NV_shader_sm_builtins", true },
    { "VK_NV_shader_subgroup_partitioned", true },
    { "VK_NV_shading_rate_image", true },
    { "VK_NV_viewport_array2", true },
    { "VK_NV_viewport_swizzle", true },
    { "VK_QCOM_filter_cubic_clamp", true },
    { "VK_QCOM_filter_cubic_weights", true },
    { "VK_QCOM_fragment_density_map_offset", true },
    { "VK_QCOM_image_processing", true },
    { "VK_QCOM_image_processing2", true },
    { "VK_QCOM_multiview_per_view_render_areas", true },
    { "VK_QCOM_multiview_per_view_viewports", true },
    { "VK_QCOM_render_pass_shader_resolve", true },
    { "VK_QCOM_render_pass_store_ops", true },
    { "VK_QCOM_render_pass_transform", true },
    { "VK_QCOM_rotated_copy_commands", true },
    { "VK_QCOM_tile_properties", true },
    { "VK_QCOM_ycbcr_degamma", true },
    { "VK_SEC_amigo_profiling", true },
    { "VK_VALVE_descriptor_set_host_mapping", true },
    { "VK_VALVE_mutable_descriptor_type", true },
};
// cỡ struct theo sType, xếp tăng dần
static const struct { u32 type, size; } vk_struct[] = {
    {0,48},{1,64},{2,40},{3,72},{4,72},{5,32},{6,40},{7,96},
    {8,24},{9,24},{10,24},{11,32},{12,56},{13,56},{14,88},{15,80},
    {16,40},{17,40},{18,48},{19,48},{20,32},{21,24},{22,48},{23,64},
    {24,48},{25,104},{26,56},{27,32},{28,144},{29,96},{30,48},{31,80},
    {32,32},{33,40},{34,40},{35,64},{36,56},{37,64},{38,64},{39,24},
    {40,32},{41,56},{42,32},{43,64},{44,56},{45,72},{46,24},{49,64},
    {50,112},{51,208},{52,736},{53,80},{54,216},{1000001000,104},{1000001001,64},{1000002000,32},
    {1000002001,64},{1000003000,56},{1000006000,40},{1000008000,32},{1000009000,40},{1000011000,40},{1000018000,24},{1000022000,40},
    {1000022001,56},{1000022002,40},{1000023000,32},{1000023001,336},{1000023002,48},{1000023003,48},{1000023004,48},{1000023005,64},
    {1000023006,40},{1000023007,24},{1000023008,56},{1000023009,24},{1000023010,24},{1000023011,32},{1000023012,24},{1000023013,32},
    {1000023014,24},{1000023015,56},{1000023016,24},{1000024000,120},{1000024001,24},{1000024002,24},{1000026000,24},{1000026001,24},
    {1000026002,32},{1000028000,24},{1000028001,64},{1000028002,24},{1000029000,32},{1000029001,32},{1000029002,88},{1000030000,40},
    {1000030001,32},{1000038001,32},{1000038002,48},{1000038003,48},{1000038004,24},{1000038005,32},{1000038006,32},{1000038008,40},
    {1000038009,64},{1000038011,64},{1000038012,32},{1000038013,24},{1000039001,40},{1000039002,64},{1000039003,40},{1000039004,24},
    {1000039005,32},{1000039006,32},{1000039009,40},{1000039010,64},{1000039012,56},{1000039013,40},{1000039014,32},{1000040001,40},
    {1000040004,32},{1000040005,48},{1000040006,24},{1000041000,24},{1000044000,72},{1000044001,72},{1000044002,40},{1000044003,24},
    {1000044004,56},{1000044006,40},{1000044007,32},{1000044008,40},{1000044009,24},{1000050000,24},{1000053000,64},{1000053001,32},
    {1000053002,24},{1000056000,24},{1000056001,24},{1000057000,32},{1000057001,32},{1000058000,72},{1000059000,240},{1000059001,840},
    {1000059002,32},{1000059003,48},{1000059004,40},{1000059005,40},{1000059006,536},{1000059007,40},{1000059008,40},{1000060000,24},
    {1000060003,32},{1000060004,24},{1000060005,64},{1000060006,24},{1000060007,152},{1000060008,24},{1000060009,32},{1000060010,56},
    {1000060011,40},{1000060012,24},{1000060013,32},{1000060014,48},{1000061000,32},{1000062000,32},{1000063000,24},{1000066000,24},
    {1000067000,24},{1000067001,24},{1000068000,32},{1000068001,24},{1000068002,32},{1000070000,288},{1000070001,32},{1000071000,24},
    {1000071001,32},{1000071002,32},{1000071003,32},{1000071004,64},{1000072000,24},{1000072001,24},{1000072002,24},{1000073000,40},
    {1000073001,40},{1000073002,24},{1000073003,32},{1000074000,24},{1000074001,24},{1000074002,32},{1000075000,72},{1000076000,24},
    {1000076001,32},{1000077000,24},{1000078000,48},{1000078001,40},{1000078002,48},{1000078003,32},{1000079000,40},{1000079001,32},
    {1000080000,24},{1000081000,24},{1000081001,24},{1000081002,40},{1000082000,24},{1000083000,32},{1000084000,32},{1000085000,72},
    {1000087000,32},{1000090000,72},{1000091000,24},{1000091001,24},{1000091002,24},{1000091003,24},{1000092000,32},{1000094000,32},
    {1000097000,24},{1000098000,32},{1000099000,24},{1000099001,40},{1000101000,56},{1000101001,32},{1000102000,24},{1000102001,24},
    {1000105000,64},{1000108000,24},{1000108001,32},{1000108002,48},{1000108003,32},{1000109000,56},{1000109001,32},{1000109002,88},
    {1000109003,48},{1000109004,80},{1000109005,24},{1000109006,16},{1000110000,24},{1000111000,24},{1000112000,24},{1000112001,32},
    {1000113000,24},{1000114000,48},{1000114001,40},{1000114002,32},{1000115000,40},{1000115001,32},{1000116000,24},{1000116001,24},
    {1000116002,32},{1000116003,24},{1000116004,32},{1000116005,48},{1000116006,792},{1000117000,24},{1000117001,32},{1000117002,24},
    {1000117003,24},{1000119000,24},{1000119001,72},{1000119002,24},{1000120000,24},{1000121000,64},{1000121001,32},{1000121002,40},
    {1000121003,32},{1000121004,88},{1000122000,32},{1000123000,32},{1000127000,24},{1000127001,32},{1000128000,40},{1000128001,56},
    {1000128002,40},{1000128003,96},{1000128004,48},{1000129000,24},{1000129001,32},{1000129002,72},{1000129003,24},{1000129004,24},
    {1000129005,24},{1000129006,72},{1000130000,24},{1000130001,24},{1000134000,24},{1000134001,40},{1000134002,24},{1000134003,64},
    {1000134004,32},{1000138000,24},{1000138001,40},{1000138002,32},{1000138003,24},{1000143000,40},{1000143001,48},{1000143002,64},
    {1000143003,48},{1000143004,24},{1000145000,24},{1000145001,24},{1000145002,24},{1000145003,32},{1000146000,24},{1000146001,24},
    {1000146002,24},{1000146003,40},{1000146004,64},{1000147000,32},{1000148000,24},{1000148001,40},{1000148002,32},{1000149000,32},
    {1000150000,80},{1000150002,24},{1000150003,32},{1000150004,32},{1000150005,64},{1000150006,96},{1000150007,32},{1000150009,24},
    {1000150010,40},{1000150011,40},{1000150012,40},{1000150013,40},{1000150014,64},{1000150015,104},{1000150016,48},{1000150017,64},
    {1000150018,24},{1000150020,40},{1000152000,40},{1000154000,24},{1000154001,24},{1000156000,64},{1000156001,24},{1000156002,24},
    {1000156003,24},{1000156004,24},{1000156005,24},{1000157000,40},{1000157001,40},{1000158000,32},{1000158002,40},{1000158003,32},
    {1000158004,40},{1000158005,24},{1000158006,32},{1000160000,40},{1000160001,24},{1000161000,32},{1000161001,96},{1000161002,112},
    {1000161003,32},{1000161004,24},{1000163000,80},{1000163001,24},{1000164000,32},{1000164001,24},{1000164002,32},{1000164005,32},
    {1000165000,80},{1000165001,64},{1000165003,168},{1000165004,96},{1000165005,40},{1000165006,56},{1000165007,32},{1000165008,32},
    {1000165009,64},{1000165011,40},{1000165012,40},{1000166000,24},{1000166001,24},{1000168000,32},{1000168001,24},{1000170000,24},
    {1000170001,24},{1000174000,24},{1000175000,24},{1000177000,32},{1000178000,32},{1000178001,24},{1000178002,24},{1000180000,24},
    {1000181000,24},{1000183000,24},{1000184000,24},{1000185000,72},{1000187001,40},{1000187002,64},{1000187004,40},{1000187005,24},
    {1000189000,24},{1000190000,24},{1000190001,32},{1000190002,24},{1000192000,40},{1000196000,536},{1000197000,88},{1000199000,32},
    {1000199001,32},{1000201000,24},{1000202000,24},{1000202001,88},{1000203000,24},{1000204000,24},{1000205000,32},{1000205002,24},
    {1000206000,32},{1000206001,24},{1000207000,24},{1000207001,24},{1000207002,32},{1000207003,48},{1000207004,40},{1000207005,32},
    {1000209000,24},{1000210000,24},{1000210001,24},{1000210002,24},{1000210003,24},{1000210004,32},{1000210005,24},{1000211000,32},
    {1000212000,32},{1000213000,24},{1000213001,24},{1000215000,24},{1000217000,32},{1000218000,32},{1000218001,40},{1000218002,24},
    {1000221000,24},{1000225000,32},{1000225001,24},{1000225002,24},{1000226000,32},{1000226001,32},{1000226002,96},{1000226003,32},
    {1000226004,32},{1000227000,24},{1000229000,24},{1000234000,24},{1000237000,272},{1000238000,24},{1000238001,24},{1000239000,24},
    {1000240000,24},{1000241000,24},{1000241001,24},{1000241002,24},{1000244000,32},{1000244001,24},{1000244002,24},{1000245000,1048},
    {1000246000,24},{1000247000,48},{1000248000,24},{1000249000,24},{1000249001,48},{1000249002,24},{1000250000,24},{1000250001,24},
    {1000250002,32},{1000251000,32},{1000252000,24},{1000253000,24},{1000254000,24},{1000254001,24},{1000254002,24},{1000255000,24},
    {1000255001,24},{1000255002,24},{1000256000,24},{1000257000,32},{1000257002,24},{1000257003,24},{1000257004,24},{1000259000,40},
    {1000259001,32},{1000259002,24},{1000260000,64},{1000261000,24},{1000265000,24},{1000267000,24},{1000269000,24},{1000269001,24},
    {1000269002,536},{1000269003,32},{1000269004,544},{1000269005,552},{1000270000,24},{1000270001,72},{1000270002,72},{1000270003,72},
    {1000270004,48},{1000270005,48},{1000270006,56},{1000270007,64},{1000270008,24},{1000270009,24},{1000271000,48},{1000271001,32},
    {1000273000,64},{1000274000,24},{1000274001,48},{1000274002,32},{1000275000,24},{1000275001,32},{1000275002,32},{1000275003,32},
    {1000275004,32},{1000275005,40},{1000276000,24},{1000277000,56},{1000277001,48},{1000277002,48},{1000277003,88},{1000277004,56},
    {1000277005,120},{1000277006,48},{1000277007,24},{1000278000,24},{1000278001,32},{1000280000,24},{1000280001,136},{1000281000,24},
    {1000281001,48},{1000282000,40},{1000282001,24},{1000283000,32},{1000283001,32},{1000283002,24},{1000284000,24},{1000284001,40},
    {1000284002,64},{1000286000,32},{1000286001,32},{1000287000,40},{1000287001,24},{1000287002,24},{1000290000,32},{1000292000,24},
    {1000292001,24},{1000292002,24},{1000294000,32},{1000294001,24},{1000295000,24},{1000295001,24},{1000295002,24},{1000297000,24},
    {1000299000,128},{1000299001,48},{1000299002,40},{1000299003,56},{1000299004,32},{1000299005,24},{1000299006,32},{1000299007,24},
    {1000299008,24},{1000299009,24},{1000299010,24},{1000300000,24},{1000300001,24},{1000307000,32},{1000307001,32},{1000307002,88},
    {1000307003,24},{1000307004,24},{1000310000,24},{1000311000,24},{1000311001,16},{1000314000,48},{1000314001,80},{1000314002,96},
    {1000314003,64},{1000314004,64},{1000314005,48},{1000314006,32},{1000314007,24},{1000314008,24},{1000314009,32},{1000316000,256},
    {1000316001,24},{1000316002,32},{1000316003,40},{1000316004,32},{1000316005,24},{1000316006,24},{1000316007,24},{1000316008,24},
    {1000316009,32},{1000316010,24},{1000316011,32},{1000316012,24},{1000320000,24},{1000320001,24},{1000320002,24},{1000321000,24},
    {1000322000,24},{1000323000,24},{1000325000,24},{1000326000,24},{1000326001,32},{1000326002,32},{1000327000,24},{1000327001,24},
    {1000327002,24},{1000328000,40},{1000328001,160},{1000330000,24},{1000332000,24},{1000332001,32},{1000333000,24},{1000335000,24},
    {1000336000,32},{1000337000,48},{1000337001,56},{1000337002,48},{1000337003,56},{1000337004,64},{1000337005,56},{1000337006,40},
    {1000337007,88},{1000337008,96},{1000337009,72},{1000337010,88},{1000338000,24},{1000338001,32},{1000338002,56},{1000338003,32},
    {1000338004,24},{1000339000,24},{1000340000,24},{1000341000,24},{1000341001,32},{1000341002,296},{1000342000,32},{1000344000,24},
    {1000346000,40},{1000347000,40},{1000347001,48},{1000348013,24},{1000351000,24},{1000351002,32},{1000352000,24},{1000352001,32},
    {1000352002,32},{1000353000,56},{1000354000,24},{1000354001,48},{1000355000,24},{1000355001,24},{1000356000,24},{1000360000,40},
    {1000364001,24},{1000364002,32},{1000365001,32},{1000366001,32},{1000366002,32},{1000366003,104},{1000366004,120},{1000366005,32},
    {1000366006,80},{1000366007,136},{1000366008,24},{1000366009,40},{1000369000,32},{1000369001,24},{1000369002,24},{1000370000,24},
    {1000371000,32},{1000371001,24},{1000372000,32},{1000372001,24},{1000375000,24},{1000375001,88},{1000376000,24},{1000376001,24},
    {1000376002,24},{1000377000,32},{1000378000,40},{1000381000,24},{1000381001,32},{1000382000,32},{1000386000,24},{1000388000,24},
    {1000388001,88},{1000391000,24},{1000391001,24},{1000392000,24},{1000392001,24},{1000393000,24},{1000395000,32},{1000395001,32},
    {1000396000,96},{1000396001,24},{1000396002,40},{1000396003,40},{1000396004,40},{1000396005,32},{1000396006,24},{1000396007,64},
    {1000396008,40},{1000396009,72},{1000397000,24},{1000397001,24},{1000397002,128},{1000404000,24},{1000404001,56},{1000404002,24},
    {1000411000,24},{1000411001,40},{1000412000,24},{1000413000,24},{1000413001,24},{1000413002,24},{1000413003,32},{1000415000,32},
    {1000417000,24},{1000417001,24},{1000417002,24},{1000418000,24},{1000418001,24},{1000420000,24},{1000420001,32},{1000420002,32},
    {1000421000,24},{1000422000,24},{1000424000,24},{1000424001,32},{1000424002,32},{1000424003,32},{1000424004,32},{1000425000,24},
    {1000425001,24},{1000425002,32},{1000426000,24},{1000426001,24},{1000427000,24},{1000427001,32},{1000428000,32},{1000428001,40},
    {1000428002,32},{1000430000,24},{1000437000,24},{1000440000,32},{1000440001,48},{1000440002,40},{1000451000,32},{1000451001,24},
    {1000453000,24},{1000455000,144},{1000455001,24},{1000458000,24},{1000458001,24},{1000458002,24},{1000458003,24},{1000459000,32},
    {1000459001,32},{1000462000,24},{1000462001,32},{1000462002,32},{1000462003,56},{1000464000,24},{1000464001,64},{1000464002,24},
    {1000464003,24},{1000464004,56},{1000464005,32},{1000464010,32},{1000465000,24},{1000466000,24},{1000468000,24},{1000468001,32},
    {1000468002,24},{1000470000,24},{1000470001,40},{1000470003,40},{1000470004,32},{1000470005,24},{1000470006,24},{1000481000,24},
    {1000482000,24},{1000482001,40},{1000482002,96},{1000484000,24},{1000484001,48},{1000485000,24},{1000485001,32},{1000488000,24},
    {1000490000,24},{1000490001,24},{1000492000,24},{1000492001,32},{1000496000,32},{1000497000,24},{1000497001,32},{1000498000,24},
    {1000499000,24},{1000505000,32},{1000505001,32},{1000505002,32},{1000505003,32},{1000505004,128},{1000505005,24},{1000505006,24},
    {1000505007,24},{1000505008,32},{1000506000,24},{1000506001,56},{1000506002,24},{1000510000,24},{1000510001,32},{1000515000,24},
    {1000515001,32},{1000516000,24},{1000518000,24},{1000518001,24},{1000518002,32},{1000519000,24},{1000519001,24},{1000519002,24},
    {1000520000,24},{1000520001,24},{1000521000,24},{1000524000,24},{1000525000,24},{1000529000,32},{1000529001,80},{1000529002,24},
    {1000529003,24},{1000529004,24},{1000530000,24},{1000545000,24},{1000545001,32},{1000545002,24},{1000545003,64},{1000545004,48},
    {1000545005,48},{1000545006,48},{1000545007,56},{1000545008,40},{1000546000,24},
};
#define FN(n) (atomic_load_explicit(&vk_fn[C_##n], memory_order_relaxed) ? atomic_load_explicit(&vk_fn[C_##n], memory_order_relaxed) : vk_need(C_##n))
#define H(n) ((PFN_##n)FN(n))
static void *vk_need(int k);
static inline u64 fp_enter(void);
static inline void fp_leave(u64 v);
static u64 h_vkCreateInstance(Cpu *c);
static u64 h_vkDestroyInstance(Cpu *c);
static u64 h_vkGetInstanceProcAddr(Cpu *c);
static u64 h_vkGetDeviceProcAddr(Cpu *c);
static u64 h_vkCreateDevice(Cpu *c);
static u64 h_vkDestroyDevice(Cpu *c);
static u64 h_vkEnumerateInstanceExtensionProperties(Cpu *c);
static u64 h_vkEnumerateDeviceExtensionProperties(Cpu *c);
static u64 h_vkEnumerateInstanceLayerProperties(Cpu *c);
static u64 h_vkEnumerateDeviceLayerProperties(Cpu *c);
static u64 h_vkGetDeviceQueue(Cpu *c);
static u64 h_vkQueueSubmit(Cpu *c);
static u64 h_vkQueueWaitIdle(Cpu *c);
static u64 h_vkAllocateMemory(Cpu *c);
static u64 h_vkFreeMemory(Cpu *c);
static u64 h_vkMapMemory(Cpu *c);
static u64 h_vkQueueBindSparse(Cpu *c);
static u64 h_vkCreateImage(Cpu *c);
static u64 h_vkEnumerateInstanceVersion(Cpu *c);
static u64 h_vkBindImageMemory2(Cpu *c);
static u64 h_vkGetPhysicalDeviceFeatures2(Cpu *c);
static u64 h_vkGetDeviceQueue2(Cpu *c);
static u64 h_vkQueueSubmit2(Cpu *c);
static u64 h_vkDestroySurfaceKHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceSurfaceSupportKHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceSurfaceFormatsKHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceSurfacePresentModesKHR(Cpu *c);
static u64 h_vkCreateSwapchainKHR(Cpu *c);
static u64 h_vkDestroySwapchainKHR(Cpu *c);
static u64 h_vkGetSwapchainImagesKHR(Cpu *c);
static u64 h_vkAcquireNextImageKHR(Cpu *c);
static u64 h_vkQueuePresentKHR(Cpu *c);
static u64 h_vkGetDeviceGroupPresentCapabilitiesKHR(Cpu *c);
static u64 h_vkGetDeviceGroupSurfacePresentModesKHR(Cpu *c);
static u64 h_vkGetPhysicalDevicePresentRectanglesKHR(Cpu *c);
static u64 h_vkAcquireNextImage2KHR(Cpu *c);
static u64 h_vkCreateWin32SurfaceKHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceWin32PresentationSupportKHR(Cpu *c);
static u64 h_vkCreateDebugReportCallbackEXT(Cpu *c);
static u64 h_vkDestroyDebugReportCallbackEXT(Cpu *c);
static u64 h_vkGetPhysicalDeviceFeatures2KHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceSurfaceCapabilities2KHR(Cpu *c);
static u64 h_vkGetPhysicalDeviceSurfaceFormats2KHR(Cpu *c);
static u64 h_vkCreateDebugUtilsMessengerEXT(Cpu *c);
static u64 h_vkDestroyDebugUtilsMessengerEXT(Cpu *c);
static u64 h_vkBindImageMemory2KHR(Cpu *c);
static u64 h_vkWaitForPresentKHR(Cpu *c);
static u64 h_vkMapMemory2KHR(Cpu *c);
static u64 h_vkQueueSubmit2KHR(Cpu *c);
static u64 h_vkMapMemory2(Cpu *c);
static u64 t_vkEnumeratePhysicalDevices(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkEnumeratePhysicalDevices))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceFeatures(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceFeatures))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceFormatProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkGetPhysicalDeviceFormatProperties))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceImageFormatProperties(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u32, u32, u32, u32, u64))FN(vkGetPhysicalDeviceImageFormatProperties))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceProperties))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceQueueFamilyProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceQueueFamilyProperties))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceMemoryProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceMemoryProperties))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkDeviceWaitIdle(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64))FN(vkDeviceWaitIdle))(arg(c, 0)); fp_leave(fp); return v; }
static u64 t_vkUnmapMemory(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkUnmapMemory))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkFlushMappedMemoryRanges(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkFlushMappedMemoryRanges))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkInvalidateMappedMemoryRanges(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkInvalidateMappedMemoryRanges))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetDeviceMemoryCommitment(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceMemoryCommitment))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkBindBufferMemory(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkBindBufferMemory))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkBindImageMemory(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkBindImageMemory))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetBufferMemoryRequirements(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetBufferMemoryRequirements))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageMemoryRequirements(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetImageMemoryRequirements))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageSparseMemoryRequirements(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSparseMemoryRequirements))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceSparseImageFormatProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u32, u64, u64))FN(vkGetPhysicalDeviceSparseImageFormatProperties))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6), arg(c, 7)); fp_leave(fp); return 0; }
static u64 t_vkCreateFence(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateFence))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyFence(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyFence))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkResetFences(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkResetFences))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetFenceStatus(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkGetFenceStatus))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkWaitForFences(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u32, u64))FN(vkWaitForFences))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCreateSemaphore(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateSemaphore))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroySemaphore(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroySemaphore))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateEvent(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateEvent))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyEvent(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyEvent))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetEventStatus(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkGetEventStatus))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkSetEvent(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkSetEvent))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkResetEvent(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkResetEvent))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCreateQueryPool(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateQueryPool))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyQueryPool(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyQueryPool))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetQueryPoolResults(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u32, u64, u64, u64, u32))FN(vkGetQueryPoolResults))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6), (u32)arg(c, 7)); fp_leave(fp); return v; }
static u64 t_vkCreateBuffer(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateBuffer))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyBuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyBuffer))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateBufferView(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateBufferView))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyBufferView(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyBufferView))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkDestroyImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyImage))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetImageSubresourceLayout(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSubresourceLayout))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCreateImageView(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateImageView))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyImageView(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyImageView))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateShaderModule(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateShaderModule))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyShaderModule(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyShaderModule))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreatePipelineCache(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreatePipelineCache))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyPipelineCache(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyPipelineCache))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetPipelineCacheData(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetPipelineCacheData))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkMergePipelineCaches(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64))FN(vkMergePipelineCaches))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreateGraphicsPipelines(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64, const void *, u64))FN(vkCreateGraphicsPipelines))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (const void *)NULL, arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkCreateComputePipelines(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64, const void *, u64))FN(vkCreateComputePipelines))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (const void *)NULL, arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkDestroyPipeline(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyPipeline))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreatePipelineLayout(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreatePipelineLayout))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyPipelineLayout(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyPipelineLayout))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateSampler(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateSampler))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroySampler(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroySampler))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateDescriptorSetLayout(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateDescriptorSetLayout))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyDescriptorSetLayout(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyDescriptorSetLayout))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateDescriptorPool(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateDescriptorPool))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyDescriptorPool(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyDescriptorPool))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkResetDescriptorPool(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32))FN(vkResetDescriptorPool))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkAllocateDescriptorSets(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkAllocateDescriptorSets))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkFreeDescriptorSets(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64))FN(vkFreeDescriptorSets))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkUpdateDescriptorSets(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u64))FN(vkUpdateDescriptorSets))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCreateFramebuffer(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateFramebuffer))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyFramebuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyFramebuffer))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateRenderPass(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateRenderPass))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyRenderPass(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyRenderPass))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetRenderAreaGranularity(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetRenderAreaGranularity))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCreateCommandPool(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateCommandPool))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyCommandPool(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyCommandPool))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkResetCommandPool(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32))FN(vkResetCommandPool))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkAllocateCommandBuffers(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkAllocateCommandBuffers))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkFreeCommandBuffers(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64))FN(vkFreeCommandBuffers))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkBeginCommandBuffer(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkBeginCommandBuffer))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkEndCommandBuffer(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64))FN(vkEndCommandBuffer))(arg(c, 0)); fp_leave(fp); return v; }
static u64 t_vkResetCommandBuffer(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32))FN(vkResetCommandBuffer))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdBindPipeline(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdBindPipeline))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewport(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetViewport))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetScissor(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetScissor))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetLineWidth(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, float))FN(vkCmdSetLineWidth))(arg(c, 0), argf(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBias(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, float, float, float))FN(vkCmdSetDepthBias))(arg(c, 0), argf(c, 1), argf(c, 2), argf(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetBlendConstants(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdSetBlendConstants))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBounds(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, float, float))FN(vkCmdSetDepthBounds))(arg(c, 0), argf(c, 1), argf(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilCompareMask(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32))FN(vkCmdSetStencilCompareMask))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilWriteMask(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32))FN(vkCmdSetStencilWriteMask))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilReference(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32))FN(vkCmdSetStencilReference))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindDescriptorSets(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u64, u32, u64))FN(vkCmdBindDescriptorSets))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5), (u32)arg(c, 6), arg(c, 7)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindIndexBuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32))FN(vkCmdBindIndexBuffer))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindVertexBuffers(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64))FN(vkCmdBindVertexBuffers))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdDraw(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32))FN(vkCmdDraw))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndexed(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u32))FN(vkCmdDrawIndexed))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndirect(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u32))FN(vkCmdDrawIndirect))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndexedIndirect(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u32))FN(vkCmdDrawIndexedIndirect))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdDispatch(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32))FN(vkCmdDispatch))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdDispatchIndirect(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdDispatchIndirect))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyBuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u64))FN(vkCmdCopyBuffer))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64, u32, u32, u64))FN(vkCmdCopyImage))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdBlitImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64, u32, u32, u64, u32))FN(vkCmdBlitImage))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6), (u32)arg(c, 7)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyBufferToImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u32, u64))FN(vkCmdCopyBufferToImage))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyImageToBuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64, u32, u64))FN(vkCmdCopyImageToBuffer))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdUpdateBuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64))FN(vkCmdUpdateBuffer))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdFillBuffer(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u32))FN(vkCmdFillBuffer))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdClearColorImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64, u32, u64))FN(vkCmdClearColorImage))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdClearDepthStencilImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64, u32, u64))FN(vkCmdClearDepthStencilImage))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdClearAttachments(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u64))FN(vkCmdClearAttachments))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdResolveImage(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64, u32, u32, u64))FN(vkCmdResolveImage))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetEvent(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkCmdSetEvent))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdResetEvent(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkCmdResetEvent))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdWaitEvents(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u32, u64, u32, u64, u32, u64))FN(vkCmdWaitEvents))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6), (u32)arg(c, 7), arg(c, 8), (u32)arg(c, 9), arg(c, 10)); fp_leave(fp); return 0; }
static u64 t_vkCmdPipelineBarrier(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u64, u32, u64, u32, u64))FN(vkCmdPipelineBarrier))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5), (u32)arg(c, 6), arg(c, 7), (u32)arg(c, 8), arg(c, 9)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginQuery(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32))FN(vkCmdBeginQuery))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndQuery(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkCmdEndQuery))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdResetQueryPool(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32))FN(vkCmdResetQueryPool))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdWriteTimestamp(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32))FN(vkCmdWriteTimestamp))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyQueryPoolResults(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32, u64, u64, u64, u32))FN(vkCmdCopyQueryPoolResults))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6), (u32)arg(c, 7)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushConstants(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32, u32, u64))FN(vkCmdPushConstants))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginRenderPass(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkCmdBeginRenderPass))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdNextSubpass(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdNextSubpass))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndRenderPass(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdEndRenderPass))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCmdExecuteCommands(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdExecuteCommands))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkBindBufferMemory2(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkBindBufferMemory2))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetDeviceGroupPeerMemoryFeatures(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u64))FN(vkGetDeviceGroupPeerMemoryFeatures))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDeviceMask(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDeviceMask))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdDispatchBase(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u32, u32))FN(vkCmdDispatchBase))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkEnumeratePhysicalDeviceGroups(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkEnumeratePhysicalDeviceGroups))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetImageMemoryRequirements2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetImageMemoryRequirements2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetBufferMemoryRequirements2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetBufferMemoryRequirements2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageSparseMemoryRequirements2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSparseMemoryRequirements2))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceProperties2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceProperties2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceFormatProperties2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkGetPhysicalDeviceFormatProperties2))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceImageFormatProperties2(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceImageFormatProperties2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceQueueFamilyProperties2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceQueueFamilyProperties2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceMemoryProperties2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceMemoryProperties2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceSparseImageFormatProperties2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetPhysicalDeviceSparseImageFormatProperties2))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkTrimCommandPool(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkTrimCommandPool))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCreateSamplerYcbcrConversion(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateSamplerYcbcrConversion))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroySamplerYcbcrConversion(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroySamplerYcbcrConversion))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCreateDescriptorUpdateTemplate(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateDescriptorUpdateTemplate))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyDescriptorUpdateTemplate(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyDescriptorUpdateTemplate))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkUpdateDescriptorSetWithTemplate(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkUpdateDescriptorSetWithTemplate))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceExternalBufferProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceExternalBufferProperties))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceExternalFenceProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceExternalFenceProperties))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceExternalSemaphoreProperties(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceExternalSemaphoreProperties))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDescriptorSetLayoutSupport(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDescriptorSetLayoutSupport))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndirectCount(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawIndirectCount))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndexedIndirectCount(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawIndexedIndirectCount))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCreateRenderPass2(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateRenderPass2))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdBeginRenderPass2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdBeginRenderPass2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdNextSubpass2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdNextSubpass2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndRenderPass2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdEndRenderPass2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkResetQueryPool(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32))FN(vkResetQueryPool))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetSemaphoreCounterValue(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetSemaphoreCounterValue))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkWaitSemaphores(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkWaitSemaphores))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkSignalSemaphore(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkSignalSemaphore))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetBufferDeviceAddress(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetBufferDeviceAddress))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetBufferOpaqueCaptureAddress(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetBufferOpaqueCaptureAddress))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetDeviceMemoryOpaqueCaptureAddress(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetDeviceMemoryOpaqueCaptureAddress))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceToolProperties(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceToolProperties))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCreatePrivateDataSlot(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreatePrivateDataSlot))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyPrivateDataSlot(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyPrivateDataSlot))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkSetPrivateData(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64, u64))FN(vkSetPrivateData))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkGetPrivateData(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64, u64))FN(vkGetPrivateData))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetEvent2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdSetEvent2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdResetEvent2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdResetEvent2))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdWaitEvents2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64))FN(vkCmdWaitEvents2))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdPipelineBarrier2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPipelineBarrier2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdWriteTimestamp2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32))FN(vkCmdWriteTimestamp2))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyBuffer2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyBuffer2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyImage2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyImage2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyBufferToImage2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyBufferToImage2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyImageToBuffer2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyImageToBuffer2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdBlitImage2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBlitImage2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdResolveImage2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdResolveImage2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginRendering(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBeginRendering))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndRendering(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdEndRendering))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCullMode(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCullMode))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetFrontFace(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetFrontFace))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetPrimitiveTopology(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetPrimitiveTopology))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewportWithCount(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetViewportWithCount))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetScissorWithCount(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetScissorWithCount))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindVertexBuffers2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64, u64, u64))FN(vkCmdBindVertexBuffers2))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthTestEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthTestEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthWriteEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthWriteEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthCompareOp(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthCompareOp))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBoundsTestEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthBoundsTestEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilTestEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetStencilTestEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilOp(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u32))FN(vkCmdSetStencilOp))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetRasterizerDiscardEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetRasterizerDiscardEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBiasEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthBiasEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetPrimitiveRestartEnable(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetPrimitiveRestartEnable))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceBufferMemoryRequirements(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceBufferMemoryRequirements))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceImageMemoryRequirements(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceImageMemoryRequirements))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceImageSparseMemoryRequirements(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetDeviceImageSparseMemoryRequirements))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceDisplayPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceDisplayPropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceDisplayPlanePropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceDisplayPlanePropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetDisplayPlaneSupportedDisplaysKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64))FN(vkGetDisplayPlaneSupportedDisplaysKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetDisplayModePropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetDisplayModePropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreateDisplayModeKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, const void *, u64))FN(vkCreateDisplayModeKHR))(arg(c, 0), arg(c, 1), arg(c, 2), (const void *)NULL, arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkGetDisplayPlaneCapabilitiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64))FN(vkGetDisplayPlaneCapabilitiesKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDebugReportMessageEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64, u32, u64, u64))FN(vkDebugReportMessageEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), arg(c, 6), arg(c, 7)); fp_leave(fp); return 0; }
static u64 t_vkDebugMarkerSetObjectTagEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkDebugMarkerSetObjectTagEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkDebugMarkerSetObjectNameEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkDebugMarkerSetObjectNameEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdDebugMarkerBeginEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdDebugMarkerBeginEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdDebugMarkerEndEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdDebugMarkerEndEXT))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCmdDebugMarkerInsertEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdDebugMarkerInsertEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceVideoCapabilitiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceVideoCapabilitiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceVideoFormatPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetPhysicalDeviceVideoFormatPropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreateVideoSessionKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateVideoSessionKHR))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyVideoSessionKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyVideoSessionKHR))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetVideoSessionMemoryRequirementsKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetVideoSessionMemoryRequirementsKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkBindVideoSessionMemoryKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64))FN(vkBindVideoSessionMemoryKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreateVideoSessionParametersKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateVideoSessionParametersKHR))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkUpdateVideoSessionParametersKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkUpdateVideoSessionParametersKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkDestroyVideoSessionParametersKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyVideoSessionParametersKHR))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginVideoCodingKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBeginVideoCodingKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndVideoCodingKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdEndVideoCodingKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdControlVideoCodingKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdControlVideoCodingKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdDecodeVideoKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdDecodeVideoKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindTransformFeedbackBuffersEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64, u64))FN(vkCmdBindTransformFeedbackBuffersEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginTransformFeedbackEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64))FN(vkCmdBeginTransformFeedbackEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndTransformFeedbackEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64))FN(vkCmdEndTransformFeedbackEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginQueryIndexedEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32, u32))FN(vkCmdBeginQueryIndexedEXT))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndQueryIndexedEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32))FN(vkCmdEndQueryIndexedEXT))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndirectByteCountEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64, u32, u32))FN(vkCmdDrawIndirectByteCountEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCreateCuModuleNVX(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateCuModuleNVX))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreateCuFunctionNVX(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateCuFunctionNVX))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyCuModuleNVX(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyCuModuleNVX))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkDestroyCuFunctionNVX(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyCuFunctionNVX))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCmdCuLaunchKernelNVX(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCuLaunchKernelNVX))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetImageViewHandleNVX(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u32 (*)(u64, u64))FN(vkGetImageViewHandleNVX))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetImageViewAddressNVX(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetImageViewAddressNVX))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdDrawIndirectCountAMD(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawIndirectCountAMD))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndexedIndirectCountAMD(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawIndexedIndirectCountAMD))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkGetShaderInfoAMD(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u32, u64, u64))FN(vkGetShaderInfoAMD))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkCmdBeginRenderingKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBeginRenderingKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndRenderingKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdEndRenderingKHR))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceExternalImageFormatPropertiesNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u32, u32, u32, u32, u32, u64))FN(vkGetPhysicalDeviceExternalImageFormatPropertiesNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6), arg(c, 7)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceProperties2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceProperties2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceFormatProperties2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkGetPhysicalDeviceFormatProperties2KHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceImageFormatProperties2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceImageFormatProperties2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceQueueFamilyProperties2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceQueueFamilyProperties2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceMemoryProperties2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkGetPhysicalDeviceMemoryProperties2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceSparseImageFormatProperties2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetPhysicalDeviceSparseImageFormatProperties2KHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceGroupPeerMemoryFeaturesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u64))FN(vkGetDeviceGroupPeerMemoryFeaturesKHR))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDeviceMaskKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDeviceMaskKHR))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdDispatchBaseKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u32, u32))FN(vkCmdDispatchBaseKHR))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkTrimCommandPoolKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkTrimCommandPoolKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkEnumeratePhysicalDeviceGroupsKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkEnumeratePhysicalDeviceGroupsKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceExternalBufferPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceExternalBufferPropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetMemoryFdKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetMemoryFdKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetMemoryFdPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u32, u64))FN(vkGetMemoryFdPropertiesKHR))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceExternalSemaphorePropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkImportSemaphoreWin32HandleKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkImportSemaphoreWin32HandleKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkImportSemaphoreFdKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkImportSemaphoreFdKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetSemaphoreFdKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetSemaphoreFdKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdPushDescriptorSetKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u64))FN(vkCmdPushDescriptorSetKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSetWithTemplateKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u64))FN(vkCmdPushDescriptorSetWithTemplateKHR))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginConditionalRenderingEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBeginConditionalRenderingEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndConditionalRenderingEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdEndConditionalRenderingEXT))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCreateDescriptorUpdateTemplateKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateDescriptorUpdateTemplateKHR))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyDescriptorUpdateTemplateKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyDescriptorUpdateTemplateKHR))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkUpdateDescriptorSetWithTemplateKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkUpdateDescriptorSetWithTemplateKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewportWScalingNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetViewportWScalingNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkReleaseDisplayEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkReleaseDisplayEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkDisplayPowerControlEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkDisplayPowerControlEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkRegisterDeviceEventEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkRegisterDeviceEventEXT))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkRegisterDisplayEventEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, const void *, u64))FN(vkRegisterDisplayEventEXT))(arg(c, 0), arg(c, 1), arg(c, 2), (const void *)NULL, arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCmdSetDiscardRectangleEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetDiscardRectangleEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDiscardRectangleEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDiscardRectangleEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDiscardRectangleModeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDiscardRectangleModeEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCreateRenderPass2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateRenderPass2KHR))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdBeginRenderPass2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdBeginRenderPass2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdNextSubpass2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdNextSubpass2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndRenderPass2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdEndRenderPass2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceExternalFencePropertiesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceExternalFencePropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkImportFenceWin32HandleKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkImportFenceWin32HandleKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkImportFenceFdKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkImportFenceFdKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetFenceFdKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetFenceFdKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64, u64))FN(vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkAcquireProfilingLockKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkAcquireProfilingLockKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkReleaseProfilingLockKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkReleaseProfilingLockKHR))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceDisplayProperties2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceDisplayProperties2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceDisplayPlaneProperties2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceDisplayPlaneProperties2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetDisplayModeProperties2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetDisplayModeProperties2KHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetDisplayPlaneCapabilities2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetDisplayPlaneCapabilities2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkSetDebugUtilsObjectNameEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkSetDebugUtilsObjectNameEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkSetDebugUtilsObjectTagEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkSetDebugUtilsObjectTagEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkQueueBeginDebugUtilsLabelEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkQueueBeginDebugUtilsLabelEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkQueueEndDebugUtilsLabelEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkQueueEndDebugUtilsLabelEXT))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkQueueInsertDebugUtilsLabelEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkQueueInsertDebugUtilsLabelEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdBeginDebugUtilsLabelEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBeginDebugUtilsLabelEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdEndDebugUtilsLabelEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdEndDebugUtilsLabelEXT))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCmdInsertDebugUtilsLabelEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdInsertDebugUtilsLabelEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkSubmitDebugUtilsMessageEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkSubmitDebugUtilsMessageEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetSampleLocationsEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdSetSampleLocationsEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceMultisamplePropertiesEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkGetPhysicalDeviceMultisamplePropertiesEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageMemoryRequirements2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetImageMemoryRequirements2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetBufferMemoryRequirements2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetBufferMemoryRequirements2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageSparseMemoryRequirements2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSparseMemoryRequirements2KHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCreateAccelerationStructureKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateAccelerationStructureKHR))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyAccelerationStructureKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyAccelerationStructureKHR))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCmdBuildAccelerationStructuresKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64))FN(vkCmdBuildAccelerationStructuresKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdBuildAccelerationStructuresIndirectKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64, u64, u64))FN(vkCmdBuildAccelerationStructuresIndirectKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkBuildAccelerationStructuresKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64, u64))FN(vkBuildAccelerationStructuresKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCopyAccelerationStructureKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkCopyAccelerationStructureKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCopyAccelerationStructureToMemoryKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkCopyAccelerationStructureToMemoryKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCopyMemoryToAccelerationStructureKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkCopyMemoryToAccelerationStructureKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkWriteAccelerationStructuresPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u32, u64, u64, u64))FN(vkWriteAccelerationStructuresPropertiesKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6)); fp_leave(fp); return v; }
static u64 t_vkCmdCopyAccelerationStructureKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyAccelerationStructureKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyAccelerationStructureToMemoryKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyAccelerationStructureToMemoryKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyMemoryToAccelerationStructureKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyMemoryToAccelerationStructureKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetAccelerationStructureDeviceAddressKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetAccelerationStructureDeviceAddressKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdWriteAccelerationStructuresPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u64, u32))FN(vkCmdWriteAccelerationStructuresPropertiesKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceAccelerationStructureCompatibilityKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceAccelerationStructureCompatibilityKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetAccelerationStructureBuildSizesKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64, u64))FN(vkGetAccelerationStructureBuildSizesKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdTraceRaysKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32, u32))FN(vkCmdTraceRaysKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6), (u32)arg(c, 7)); fp_leave(fp); return 0; }
static u64 t_vkCreateRayTracingPipelinesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u32, u64, const void *, u64))FN(vkCreateRayTracingPipelinesKHR))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4), (const void *)NULL, arg(c, 6)); fp_leave(fp); return v; }
static u64 t_vkGetRayTracingShaderGroupHandlesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u32, u64, u64))FN(vkGetRayTracingShaderGroupHandlesKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u32, u64, u64))FN(vkGetRayTracingCaptureReplayShaderGroupHandlesKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkCmdTraceRaysIndirectKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u64))FN(vkCmdTraceRaysIndirectKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkGetRayTracingShaderGroupStackSizeKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64, u32, u32))FN(vkGetRayTracingShaderGroupStackSizeKHR))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdSetRayTracingPipelineStackSizeKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetRayTracingPipelineStackSizeKHR))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCreateSamplerYcbcrConversionKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateSamplerYcbcrConversionKHR))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroySamplerYcbcrConversionKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroySamplerYcbcrConversionKHR))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkBindBufferMemory2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkBindBufferMemory2KHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetImageDrmFormatModifierPropertiesEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetImageDrmFormatModifierPropertiesEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCreateValidationCacheEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateValidationCacheEXT))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyValidationCacheEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyValidationCacheEXT))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkMergeValidationCachesEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64))FN(vkMergeValidationCachesEXT))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetValidationCacheDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetValidationCacheDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdBindShadingRateImageNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkCmdBindShadingRateImageNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewportShadingRatePaletteNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetViewportShadingRatePaletteNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoarseSampleOrderNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetCoarseSampleOrderNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCreateAccelerationStructureNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateAccelerationStructureNV))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyAccelerationStructureNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyAccelerationStructureNV))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetAccelerationStructureMemoryRequirementsNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetAccelerationStructureMemoryRequirementsNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkBindAccelerationStructureMemoryNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkBindAccelerationStructureMemoryNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdBuildAccelerationStructureNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u32, u64, u64, u64, u64))FN(vkCmdBuildAccelerationStructureNV))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u32)arg(c, 4), arg(c, 5), arg(c, 6), arg(c, 7), arg(c, 8)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyAccelerationStructureNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32))FN(vkCmdCopyAccelerationStructureNV))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdTraceRaysNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u32, u32, u32))FN(vkCmdTraceRaysNV))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6), arg(c, 7), arg(c, 8), arg(c, 9), arg(c, 10), arg(c, 11), (u32)arg(c, 12), (u32)arg(c, 13), (u32)arg(c, 14)); fp_leave(fp); return 0; }
static u64 t_vkCreateRayTracingPipelinesNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64, const void *, u64))FN(vkCreateRayTracingPipelinesNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (const void *)NULL, arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkGetRayTracingShaderGroupHandlesNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u32, u64, u64))FN(vkGetRayTracingShaderGroupHandlesNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5)); fp_leave(fp); return v; }
static u64 t_vkGetAccelerationStructureHandleNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetAccelerationStructureHandleNV))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdWriteAccelerationStructuresPropertiesNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u64, u32))FN(vkCmdWriteAccelerationStructuresPropertiesNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCompileDeferredNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32))FN(vkCompileDeferredNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetDescriptorSetLayoutSupportKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDescriptorSetLayoutSupportKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndirectCountKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawIndirectCountKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawIndexedIndirectCountKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawIndexedIndirectCountKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkGetMemoryHostPointerPropertiesEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64))FN(vkGetMemoryHostPointerPropertiesEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdWriteBufferMarkerAMD(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64, u32))FN(vkCmdWriteBufferMarkerAMD))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceCalibrateableTimeDomainsEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetCalibratedTimestampsEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64, u64))FN(vkGetCalibratedTimestampsEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCmdDrawMeshTasksNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32))FN(vkCmdDrawMeshTasksNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMeshTasksIndirectNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u32))FN(vkCmdDrawMeshTasksIndirectNV))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMeshTasksIndirectCountNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawMeshTasksIndirectCountNV))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetExclusiveScissorEnableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetExclusiveScissorEnableNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetExclusiveScissorNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetExclusiveScissorNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCheckpointNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdSetCheckpointNV))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetQueueCheckpointDataNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetQueueCheckpointDataNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetSemaphoreCounterValueKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetSemaphoreCounterValueKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkWaitSemaphoresKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkWaitSemaphoresKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkSignalSemaphoreKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkSignalSemaphoreKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkInitializePerformanceApiINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkInitializePerformanceApiINTEL))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkUninitializePerformanceApiINTEL(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkUninitializePerformanceApiINTEL))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetPerformanceMarkerINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCmdSetPerformanceMarkerINTEL))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdSetPerformanceStreamMarkerINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCmdSetPerformanceStreamMarkerINTEL))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdSetPerformanceOverrideINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCmdSetPerformanceOverrideINTEL))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkAcquirePerformanceConfigurationINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkAcquirePerformanceConfigurationINTEL))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkReleasePerformanceConfigurationINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkReleasePerformanceConfigurationINTEL))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkQueueSetPerformanceConfigurationINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkQueueSetPerformanceConfigurationINTEL))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetPerformanceParameterINTEL(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkGetPerformanceParameterINTEL))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceFragmentShadingRatesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceFragmentShadingRatesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSetFragmentShadingRateKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdSetFragmentShadingRateKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetBufferDeviceAddressEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetBufferDeviceAddressEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceToolPropertiesEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceToolPropertiesEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceCooperativeMatrixPropertiesNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetBufferDeviceAddressKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetBufferDeviceAddressKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetBufferOpaqueCaptureAddressKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetBufferOpaqueCaptureAddressKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetDeviceMemoryOpaqueCaptureAddressKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetDeviceMemoryOpaqueCaptureAddressKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdSetLineStippleEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u16))FN(vkCmdSetLineStippleEXT))(arg(c, 0), (u32)arg(c, 1), (u16)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkResetQueryPoolEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32))FN(vkResetQueryPoolEXT))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCullModeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCullModeEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetFrontFaceEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetFrontFaceEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetPrimitiveTopologyEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetPrimitiveTopologyEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewportWithCountEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetViewportWithCountEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetScissorWithCountEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetScissorWithCountEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindVertexBuffers2EXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64, u64, u64, u64))FN(vkCmdBindVertexBuffers2EXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthTestEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthTestEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthWriteEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthWriteEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthCompareOpEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthCompareOpEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBoundsTestEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthBoundsTestEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilTestEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetStencilTestEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetStencilOpEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32, u32, u32))FN(vkCmdSetStencilOpEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCreateDeferredOperationKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, const void *, u64))FN(vkCreateDeferredOperationKHR))(arg(c, 0), (const void *)NULL, arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkDestroyDeferredOperationKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyDeferredOperationKHR))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetDeferredOperationMaxConcurrencyKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u32 (*)(u64, u64))FN(vkGetDeferredOperationMaxConcurrencyKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetDeferredOperationResultKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkGetDeferredOperationResultKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkDeferredOperationJoinKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkDeferredOperationJoinKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetPipelineExecutablePropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetPipelineExecutablePropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetPipelineExecutableStatisticsKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetPipelineExecutableStatisticsKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetPipelineExecutableInternalRepresentationsKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetPipelineExecutableInternalRepresentationsKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCopyMemoryToImageEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCopyMemoryToImageEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCopyImageToMemoryEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCopyImageToMemoryEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCopyImageToImageEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCopyImageToImageEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkTransitionImageLayoutEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkTransitionImageLayoutEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetImageSubresourceLayout2EXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSubresourceLayout2EXT))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkUnmapMemory2KHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkUnmapMemory2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetGeneratedCommandsMemoryRequirementsNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetGeneratedCommandsMemoryRequirementsNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdPreprocessGeneratedCommandsNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPreprocessGeneratedCommandsNV))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdExecuteGeneratedCommandsNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdExecuteGeneratedCommandsNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindPipelineShaderGroupNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32))FN(vkCmdBindPipelineShaderGroupNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCreateIndirectCommandsLayoutNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateIndirectCommandsLayoutNV))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyIndirectCommandsLayoutNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyIndirectCommandsLayoutNV))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBias2EXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdSetDepthBias2EXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkAcquireDrmDisplayEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkAcquireDrmDisplayEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetDrmDisplayEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u32, u64))FN(vkGetDrmDisplayEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreatePrivateDataSlotEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreatePrivateDataSlotEXT))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyPrivateDataSlotEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyPrivateDataSlotEXT))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkSetPrivateDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64, u64))FN(vkSetPrivateDataEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkGetPrivateDataEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64, u64))FN(vkGetPrivateDataEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetEncodedVideoSessionParametersKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64, u64))FN(vkGetEncodedVideoSessionParametersKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCmdEncodeVideoKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdEncodeVideoKHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetEvent2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdSetEvent2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdResetEvent2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdResetEvent2KHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdWaitEvents2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64))FN(vkCmdWaitEvents2KHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdPipelineBarrier2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPipelineBarrier2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdWriteTimestamp2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32))FN(vkCmdWriteTimestamp2KHR))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdWriteBufferMarker2AMD(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u32))FN(vkCmdWriteBufferMarker2AMD))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkGetQueueCheckpointData2NV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetQueueCheckpointData2NV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDescriptorSetLayoutSizeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDescriptorSetLayoutSizeEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDescriptorSetLayoutBindingOffsetEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u64))FN(vkGetDescriptorSetLayoutBindingOffsetEXT))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetDescriptorEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetDescriptorEXT))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindDescriptorBuffersEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdBindDescriptorBuffersEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDescriptorBufferOffsetsEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u64, u64))FN(vkCmdSetDescriptorBufferOffsetsEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindDescriptorBufferEmbeddedSamplersEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32))FN(vkCmdBindDescriptorBufferEmbeddedSamplersEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetBufferOpaqueCaptureDescriptorDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetBufferOpaqueCaptureDescriptorDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetImageOpaqueCaptureDescriptorDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetImageOpaqueCaptureDescriptorDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetImageViewOpaqueCaptureDescriptorDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetImageViewOpaqueCaptureDescriptorDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetSamplerOpaqueCaptureDescriptorDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetSamplerOpaqueCaptureDescriptorDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSetFragmentShadingRateEnumNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetFragmentShadingRateEnumNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMeshTasksEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32))FN(vkCmdDrawMeshTasksEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMeshTasksIndirectEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u32))FN(vkCmdDrawMeshTasksIndirectEXT))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMeshTasksIndirectCountEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u64, u32, u32))FN(vkCmdDrawMeshTasksIndirectCountEXT))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u32)arg(c, 5), (u32)arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyBuffer2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyBuffer2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyImage2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyImage2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyBufferToImage2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyBufferToImage2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyImageToBuffer2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyImageToBuffer2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdBlitImage2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBlitImage2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdResolveImage2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdResolveImage2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceFaultInfoEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetDeviceFaultInfoEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkAcquireWinrtDisplayNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkAcquireWinrtDisplayNV))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkGetWinrtDisplayNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkGetWinrtDisplayNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSetVertexInputEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u64))FN(vkCmdSetVertexInputEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSubpassShadingHUAWEI(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64))FN(vkCmdSubpassShadingHUAWEI))(arg(c, 0)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindInvocationMaskHUAWEI(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32))FN(vkCmdBindInvocationMaskHUAWEI))(arg(c, 0), arg(c, 1), (u32)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetMemoryRemoteAddressNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetMemoryRemoteAddressNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetPipelinePropertiesEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPipelinePropertiesEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSetPatchControlPointsEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetPatchControlPointsEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetRasterizerDiscardEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetRasterizerDiscardEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthBiasEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthBiasEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetLogicOpEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetLogicOpEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetPrimitiveRestartEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetPrimitiveRestartEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetColorWriteEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetColorWriteEnableEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdTraceRaysIndirect2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdTraceRaysIndirect2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMultiEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u32))FN(vkCmdDrawMultiEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawMultiIndexedEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u32, u64))FN(vkCmdDrawMultiIndexedEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), (u32)arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCreateMicromapEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateMicromapEXT))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyMicromapEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyMicromapEXT))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkCmdBuildMicromapsEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdBuildMicromapsEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkBuildMicromapsEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64))FN(vkBuildMicromapsEXT))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCopyMicromapEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkCopyMicromapEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCopyMicromapToMemoryEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkCopyMicromapToMemoryEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCopyMemoryToMicromapEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkCopyMemoryToMicromapEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkWriteMicromapsPropertiesEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u32, u64, u64, u64))FN(vkWriteMicromapsPropertiesEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6)); fp_leave(fp); return v; }
static u64 t_vkCmdCopyMicromapEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyMicromapEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyMicromapToMemoryEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyMicromapToMemoryEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyMemoryToMicromapEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdCopyMemoryToMicromapEXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdWriteMicromapsPropertiesEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u64, u32))FN(vkCmdWriteMicromapsPropertiesEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4), (u32)arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceMicromapCompatibilityEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceMicromapCompatibilityEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetMicromapBuildSizesEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64))FN(vkGetMicromapBuildSizesEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawClusterHUAWEI(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u32))FN(vkCmdDrawClusterHUAWEI))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdDrawClusterIndirectHUAWEI(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdDrawClusterIndirectHUAWEI))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkSetDeviceMemoryPriorityEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, float))FN(vkSetDeviceMemoryPriorityEXT))(arg(c, 0), arg(c, 1), argf(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceBufferMemoryRequirementsKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceBufferMemoryRequirementsKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceImageMemoryRequirementsKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceImageMemoryRequirementsKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceImageSparseMemoryRequirementsKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetDeviceImageSparseMemoryRequirementsKHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetDescriptorSetLayoutHostMappingInfoVALVE(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDescriptorSetLayoutHostMappingInfoVALVE))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDescriptorSetHostMappingVALVE(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDescriptorSetHostMappingVALVE))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyMemoryIndirectNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32))FN(vkCmdCopyMemoryIndirectNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdCopyMemoryToImageIndirectNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u32, u32, u64, u32, u64))FN(vkCmdCopyMemoryToImageIndirectNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), (u32)arg(c, 3), arg(c, 4), (u32)arg(c, 5), arg(c, 6)); fp_leave(fp); return 0; }
static u64 t_vkCmdDecompressMemoryNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdDecompressMemoryNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdDecompressMemoryIndirectCountNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32))FN(vkCmdDecompressMemoryIndirectCountNV))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetPipelineIndirectMemoryRequirementsNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetPipelineIndirectMemoryRequirementsNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdUpdatePipelineIndirectBufferNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdUpdatePipelineIndirectBufferNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPipelineIndirectDeviceAddressNV(Cpu *c) { u64 fp = fp_enter(); u64 v = ((u64 (*)(u64, u64))FN(vkGetPipelineIndirectDeviceAddressNV))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdSetTessellationDomainOriginEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetTessellationDomainOriginEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthClampEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthClampEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetPolygonModeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetPolygonModeEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetRasterizationSamplesEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetRasterizationSamplesEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetSampleMaskEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetSampleMaskEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetAlphaToCoverageEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetAlphaToCoverageEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetAlphaToOneEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetAlphaToOneEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetLogicOpEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetLogicOpEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetColorBlendEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetColorBlendEnableEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetColorBlendEquationEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetColorBlendEquationEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetColorWriteMaskEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetColorWriteMaskEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetRasterizationStreamEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetRasterizationStreamEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetConservativeRasterizationModeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetConservativeRasterizationModeEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetExtraPrimitiveOverestimationSizeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, float))FN(vkCmdSetExtraPrimitiveOverestimationSizeEXT))(arg(c, 0), argf(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthClipEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthClipEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetSampleLocationsEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetSampleLocationsEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetColorBlendAdvancedEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetColorBlendAdvancedEXT))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetProvokingVertexModeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetProvokingVertexModeEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetLineRasterizationModeEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetLineRasterizationModeEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetLineStippleEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetLineStippleEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDepthClipNegativeOneToOneEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetDepthClipNegativeOneToOneEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewportWScalingEnableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetViewportWScalingEnableNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetViewportSwizzleNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u32, u64))FN(vkCmdSetViewportSwizzleNV))(arg(c, 0), (u32)arg(c, 1), (u32)arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoverageToColorEnableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCoverageToColorEnableNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoverageToColorLocationNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCoverageToColorLocationNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoverageModulationModeNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCoverageModulationModeNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoverageModulationTableEnableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCoverageModulationTableEnableNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoverageModulationTableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64))FN(vkCmdSetCoverageModulationTableNV))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetShadingRateImageEnableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetShadingRateImageEnableNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetRepresentativeFragmentTestEnableNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetRepresentativeFragmentTestEnableNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetCoverageReductionModeNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetCoverageReductionModeNV))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetShaderModuleIdentifierEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetShaderModuleIdentifierEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetShaderModuleCreateInfoIdentifierEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetShaderModuleCreateInfoIdentifierEXT))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceOpticalFlowImageFormatsNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetPhysicalDeviceOpticalFlowImageFormatsNV))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCreateOpticalFlowSessionNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, const void *, u64))FN(vkCreateOpticalFlowSessionNV))(arg(c, 0), arg(c, 1), (const void *)NULL, arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkDestroyOpticalFlowSessionNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyOpticalFlowSessionNV))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkBindOpticalFlowSessionImageNV(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u32, u64, u32))FN(vkBindOpticalFlowSessionImageNV))(arg(c, 0), arg(c, 1), (u32)arg(c, 2), arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCmdOpticalFlowExecuteNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkCmdOpticalFlowExecuteNV))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindIndexBuffer2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u32))FN(vkCmdBindIndexBuffer2KHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkGetRenderingAreaGranularityKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetRenderingAreaGranularityKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceImageSubresourceLayoutKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceImageSubresourceLayoutKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageSubresourceLayout2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSubresourceLayout2KHR))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCreateShadersEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, const void *, u64))FN(vkCreateShadersEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (const void *)NULL, arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkDestroyShaderEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, const void *))FN(vkDestroyShaderEXT))(arg(c, 0), arg(c, 1), (const void *)NULL); fp_leave(fp); return 0; }
static u64 t_vkGetShaderBinaryDataEXT(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetShaderBinaryDataEXT))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkCmdBindShadersEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u64))FN(vkCmdBindShadersEXT))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkGetFramebufferTilePropertiesQCOM(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64, u64))FN(vkGetFramebufferTilePropertiesQCOM))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return v; }
static u64 t_vkGetDynamicRenderingTilePropertiesQCOM(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetDynamicRenderingTilePropertiesQCOM))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkQueueNotifyOutOfBandNV(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkQueueNotifyOutOfBandNV))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSetAttachmentFeedbackLoopEnableEXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32))FN(vkCmdSetAttachmentFeedbackLoopEnableEXT))(arg(c, 0), (u32)arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64, u64))FN(vkGetPhysicalDeviceCalibrateableTimeDomainsKHR))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkGetCalibratedTimestampsKHR(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64, u64, u64))FN(vkGetCalibratedTimestampsKHR))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); fp_leave(fp); return v; }
static u64 t_vkCmdBindDescriptorSets2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBindDescriptorSets2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushConstants2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPushConstants2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSet2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPushDescriptorSet2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSetWithTemplate2KHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPushDescriptorSetWithTemplate2KHR))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetDescriptorBufferOffsets2EXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdSetDescriptorBufferOffsets2EXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBindDescriptorBufferEmbeddedSamplers2EXT))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkUnmapMemory2(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkUnmapMemory2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCmdBindIndexBuffer2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64, u32))FN(vkCmdBindIndexBuffer2))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), (u32)arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkGetRenderingAreaGranularity(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetRenderingAreaGranularity))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetDeviceImageSubresourceLayout(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64))FN(vkGetDeviceImageSubresourceLayout))(arg(c, 0), arg(c, 1), arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkGetImageSubresourceLayout2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u64))FN(vkGetImageSubresourceLayout2))(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSet(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u64, u32, u32, u64))FN(vkCmdPushDescriptorSet))(arg(c, 0), (u32)arg(c, 1), arg(c, 2), (u32)arg(c, 3), (u32)arg(c, 4), arg(c, 5)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSetWithTemplate(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64, u64, u32, u64))FN(vkCmdPushDescriptorSetWithTemplate))(arg(c, 0), arg(c, 1), arg(c, 2), (u32)arg(c, 3), arg(c, 4)); fp_leave(fp); return 0; }
static u64 t_vkCmdBindDescriptorSets2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdBindDescriptorSets2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushConstants2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPushConstants2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSet2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPushDescriptorSet2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCmdPushDescriptorSetWithTemplate2(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u64))FN(vkCmdPushDescriptorSetWithTemplate2))(arg(c, 0), arg(c, 1)); fp_leave(fp); return 0; }
static u64 t_vkCopyMemoryToImage(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCopyMemoryToImage))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCopyImageToMemory(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCopyImageToMemory))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkCopyImageToImage(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u64))FN(vkCopyImageToImage))(arg(c, 0), arg(c, 1)); fp_leave(fp); return v; }
static u64 t_vkTransitionImageLayout(Cpu *c) { u64 fp = fp_enter(); u64 v = (u32)((i32 (*)(u64, u32, u64))FN(vkTransitionImageLayout))(arg(c, 0), (u32)arg(c, 1), arg(c, 2)); fp_leave(fp); return v; }
static u64 t_vkCmdSetLineStipple(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u16))FN(vkCmdSetLineStipple))(arg(c, 0), (u32)arg(c, 1), (u16)arg(c, 2)); fp_leave(fp); return 0; }
static u64 t_vkCmdSetLineStippleKHR(Cpu *c) { u64 fp = fp_enter(); ((void (*)(u64, u32, u16))FN(vkCmdSetLineStippleKHR))(arg(c, 0), (u32)arg(c, 1), (u16)arg(c, 2)); fp_leave(fp); return 0; }
#define VK_ROWS \
    { "vulkan-1", "vkCreateInstance", h_vkCreateInstance, NULL }, \
    { "vulkan-1", "vkDestroyInstance", h_vkDestroyInstance, NULL }, \
    { "vulkan-1", "vkEnumeratePhysicalDevices", t_vkEnumeratePhysicalDevices, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceFeatures", t_vkGetPhysicalDeviceFeatures, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceFormatProperties", t_vkGetPhysicalDeviceFormatProperties, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceImageFormatProperties", t_vkGetPhysicalDeviceImageFormatProperties, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceProperties", t_vkGetPhysicalDeviceProperties, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceQueueFamilyProperties", t_vkGetPhysicalDeviceQueueFamilyProperties, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceMemoryProperties", t_vkGetPhysicalDeviceMemoryProperties, NULL }, \
    { "vulkan-1", "vkGetInstanceProcAddr", h_vkGetInstanceProcAddr, NULL }, \
    { "vulkan-1", "vkGetDeviceProcAddr", h_vkGetDeviceProcAddr, NULL }, \
    { "vulkan-1", "vkCreateDevice", h_vkCreateDevice, NULL }, \
    { "vulkan-1", "vkDestroyDevice", h_vkDestroyDevice, NULL }, \
    { "vulkan-1", "vkEnumerateInstanceExtensionProperties", h_vkEnumerateInstanceExtensionProperties, NULL }, \
    { "vulkan-1", "vkEnumerateDeviceExtensionProperties", h_vkEnumerateDeviceExtensionProperties, NULL }, \
    { "vulkan-1", "vkEnumerateInstanceLayerProperties", h_vkEnumerateInstanceLayerProperties, NULL }, \
    { "vulkan-1", "vkEnumerateDeviceLayerProperties", h_vkEnumerateDeviceLayerProperties, NULL }, \
    { "vulkan-1", "vkGetDeviceQueue", h_vkGetDeviceQueue, NULL }, \
    { "vulkan-1", "vkQueueSubmit", h_vkQueueSubmit, NULL }, \
    { "vulkan-1", "vkQueueWaitIdle", h_vkQueueWaitIdle, NULL }, \
    { "vulkan-1", "vkDeviceWaitIdle", t_vkDeviceWaitIdle, NULL }, \
    { "vulkan-1", "vkAllocateMemory", h_vkAllocateMemory, NULL }, \
    { "vulkan-1", "vkFreeMemory", h_vkFreeMemory, NULL }, \
    { "vulkan-1", "vkMapMemory", h_vkMapMemory, NULL }, \
    { "vulkan-1", "vkUnmapMemory", t_vkUnmapMemory, NULL }, \
    { "vulkan-1", "vkFlushMappedMemoryRanges", t_vkFlushMappedMemoryRanges, NULL }, \
    { "vulkan-1", "vkInvalidateMappedMemoryRanges", t_vkInvalidateMappedMemoryRanges, NULL }, \
    { "vulkan-1", "vkGetDeviceMemoryCommitment", t_vkGetDeviceMemoryCommitment, NULL }, \
    { "vulkan-1", "vkBindBufferMemory", t_vkBindBufferMemory, NULL }, \
    { "vulkan-1", "vkBindImageMemory", t_vkBindImageMemory, NULL }, \
    { "vulkan-1", "vkGetBufferMemoryRequirements", t_vkGetBufferMemoryRequirements, NULL }, \
    { "vulkan-1", "vkGetImageMemoryRequirements", t_vkGetImageMemoryRequirements, NULL }, \
    { "vulkan-1", "vkGetImageSparseMemoryRequirements", t_vkGetImageSparseMemoryRequirements, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSparseImageFormatProperties", t_vkGetPhysicalDeviceSparseImageFormatProperties, NULL }, \
    { "vulkan-1", "vkQueueBindSparse", h_vkQueueBindSparse, NULL }, \
    { "vulkan-1", "vkCreateFence", t_vkCreateFence, NULL }, \
    { "vulkan-1", "vkDestroyFence", t_vkDestroyFence, NULL }, \
    { "vulkan-1", "vkResetFences", t_vkResetFences, NULL }, \
    { "vulkan-1", "vkGetFenceStatus", t_vkGetFenceStatus, NULL }, \
    { "vulkan-1", "vkWaitForFences", t_vkWaitForFences, NULL }, \
    { "vulkan-1", "vkCreateSemaphore", t_vkCreateSemaphore, NULL }, \
    { "vulkan-1", "vkDestroySemaphore", t_vkDestroySemaphore, NULL }, \
    { "vulkan-1", "vkCreateEvent", t_vkCreateEvent, NULL }, \
    { "vulkan-1", "vkDestroyEvent", t_vkDestroyEvent, NULL }, \
    { "vulkan-1", "vkGetEventStatus", t_vkGetEventStatus, NULL }, \
    { "vulkan-1", "vkSetEvent", t_vkSetEvent, NULL }, \
    { "vulkan-1", "vkResetEvent", t_vkResetEvent, NULL }, \
    { "vulkan-1", "vkCreateQueryPool", t_vkCreateQueryPool, NULL }, \
    { "vulkan-1", "vkDestroyQueryPool", t_vkDestroyQueryPool, NULL }, \
    { "vulkan-1", "vkGetQueryPoolResults", t_vkGetQueryPoolResults, NULL }, \
    { "vulkan-1", "vkCreateBuffer", t_vkCreateBuffer, NULL }, \
    { "vulkan-1", "vkDestroyBuffer", t_vkDestroyBuffer, NULL }, \
    { "vulkan-1", "vkCreateBufferView", t_vkCreateBufferView, NULL }, \
    { "vulkan-1", "vkDestroyBufferView", t_vkDestroyBufferView, NULL }, \
    { "vulkan-1", "vkCreateImage", h_vkCreateImage, NULL }, \
    { "vulkan-1", "vkDestroyImage", t_vkDestroyImage, NULL }, \
    { "vulkan-1", "vkGetImageSubresourceLayout", t_vkGetImageSubresourceLayout, NULL }, \
    { "vulkan-1", "vkCreateImageView", t_vkCreateImageView, NULL }, \
    { "vulkan-1", "vkDestroyImageView", t_vkDestroyImageView, NULL }, \
    { "vulkan-1", "vkCreateShaderModule", t_vkCreateShaderModule, NULL }, \
    { "vulkan-1", "vkDestroyShaderModule", t_vkDestroyShaderModule, NULL }, \
    { "vulkan-1", "vkCreatePipelineCache", t_vkCreatePipelineCache, NULL }, \
    { "vulkan-1", "vkDestroyPipelineCache", t_vkDestroyPipelineCache, NULL }, \
    { "vulkan-1", "vkGetPipelineCacheData", t_vkGetPipelineCacheData, NULL }, \
    { "vulkan-1", "vkMergePipelineCaches", t_vkMergePipelineCaches, NULL }, \
    { "vulkan-1", "vkCreateGraphicsPipelines", t_vkCreateGraphicsPipelines, NULL }, \
    { "vulkan-1", "vkCreateComputePipelines", t_vkCreateComputePipelines, NULL }, \
    { "vulkan-1", "vkDestroyPipeline", t_vkDestroyPipeline, NULL }, \
    { "vulkan-1", "vkCreatePipelineLayout", t_vkCreatePipelineLayout, NULL }, \
    { "vulkan-1", "vkDestroyPipelineLayout", t_vkDestroyPipelineLayout, NULL }, \
    { "vulkan-1", "vkCreateSampler", t_vkCreateSampler, NULL }, \
    { "vulkan-1", "vkDestroySampler", t_vkDestroySampler, NULL }, \
    { "vulkan-1", "vkCreateDescriptorSetLayout", t_vkCreateDescriptorSetLayout, NULL }, \
    { "vulkan-1", "vkDestroyDescriptorSetLayout", t_vkDestroyDescriptorSetLayout, NULL }, \
    { "vulkan-1", "vkCreateDescriptorPool", t_vkCreateDescriptorPool, NULL }, \
    { "vulkan-1", "vkDestroyDescriptorPool", t_vkDestroyDescriptorPool, NULL }, \
    { "vulkan-1", "vkResetDescriptorPool", t_vkResetDescriptorPool, NULL }, \
    { "vulkan-1", "vkAllocateDescriptorSets", t_vkAllocateDescriptorSets, NULL }, \
    { "vulkan-1", "vkFreeDescriptorSets", t_vkFreeDescriptorSets, NULL }, \
    { "vulkan-1", "vkUpdateDescriptorSets", t_vkUpdateDescriptorSets, NULL }, \
    { "vulkan-1", "vkCreateFramebuffer", t_vkCreateFramebuffer, NULL }, \
    { "vulkan-1", "vkDestroyFramebuffer", t_vkDestroyFramebuffer, NULL }, \
    { "vulkan-1", "vkCreateRenderPass", t_vkCreateRenderPass, NULL }, \
    { "vulkan-1", "vkDestroyRenderPass", t_vkDestroyRenderPass, NULL }, \
    { "vulkan-1", "vkGetRenderAreaGranularity", t_vkGetRenderAreaGranularity, NULL }, \
    { "vulkan-1", "vkCreateCommandPool", t_vkCreateCommandPool, NULL }, \
    { "vulkan-1", "vkDestroyCommandPool", t_vkDestroyCommandPool, NULL }, \
    { "vulkan-1", "vkResetCommandPool", t_vkResetCommandPool, NULL }, \
    { "vulkan-1", "vkAllocateCommandBuffers", t_vkAllocateCommandBuffers, NULL }, \
    { "vulkan-1", "vkFreeCommandBuffers", t_vkFreeCommandBuffers, NULL }, \
    { "vulkan-1", "vkBeginCommandBuffer", t_vkBeginCommandBuffer, NULL }, \
    { "vulkan-1", "vkEndCommandBuffer", t_vkEndCommandBuffer, NULL }, \
    { "vulkan-1", "vkResetCommandBuffer", t_vkResetCommandBuffer, NULL }, \
    { "vulkan-1", "vkCmdBindPipeline", t_vkCmdBindPipeline, NULL }, \
    { "vulkan-1", "vkCmdSetViewport", t_vkCmdSetViewport, NULL }, \
    { "vulkan-1", "vkCmdSetScissor", t_vkCmdSetScissor, NULL }, \
    { "vulkan-1", "vkCmdSetLineWidth", t_vkCmdSetLineWidth, NULL }, \
    { "vulkan-1", "vkCmdSetDepthBias", t_vkCmdSetDepthBias, NULL }, \
    { "vulkan-1", "vkCmdSetBlendConstants", t_vkCmdSetBlendConstants, NULL }, \
    { "vulkan-1", "vkCmdSetDepthBounds", t_vkCmdSetDepthBounds, NULL }, \
    { "vulkan-1", "vkCmdSetStencilCompareMask", t_vkCmdSetStencilCompareMask, NULL }, \
    { "vulkan-1", "vkCmdSetStencilWriteMask", t_vkCmdSetStencilWriteMask, NULL }, \
    { "vulkan-1", "vkCmdSetStencilReference", t_vkCmdSetStencilReference, NULL }, \
    { "vulkan-1", "vkCmdBindDescriptorSets", t_vkCmdBindDescriptorSets, NULL }, \
    { "vulkan-1", "vkCmdBindIndexBuffer", t_vkCmdBindIndexBuffer, NULL }, \
    { "vulkan-1", "vkCmdBindVertexBuffers", t_vkCmdBindVertexBuffers, NULL }, \
    { "vulkan-1", "vkCmdDraw", t_vkCmdDraw, NULL }, \
    { "vulkan-1", "vkCmdDrawIndexed", t_vkCmdDrawIndexed, NULL }, \
    { "vulkan-1", "vkCmdDrawIndirect", t_vkCmdDrawIndirect, NULL }, \
    { "vulkan-1", "vkCmdDrawIndexedIndirect", t_vkCmdDrawIndexedIndirect, NULL }, \
    { "vulkan-1", "vkCmdDispatch", t_vkCmdDispatch, NULL }, \
    { "vulkan-1", "vkCmdDispatchIndirect", t_vkCmdDispatchIndirect, NULL }, \
    { "vulkan-1", "vkCmdCopyBuffer", t_vkCmdCopyBuffer, NULL }, \
    { "vulkan-1", "vkCmdCopyImage", t_vkCmdCopyImage, NULL }, \
    { "vulkan-1", "vkCmdBlitImage", t_vkCmdBlitImage, NULL }, \
    { "vulkan-1", "vkCmdCopyBufferToImage", t_vkCmdCopyBufferToImage, NULL }, \
    { "vulkan-1", "vkCmdCopyImageToBuffer", t_vkCmdCopyImageToBuffer, NULL }, \
    { "vulkan-1", "vkCmdUpdateBuffer", t_vkCmdUpdateBuffer, NULL }, \
    { "vulkan-1", "vkCmdFillBuffer", t_vkCmdFillBuffer, NULL }, \
    { "vulkan-1", "vkCmdClearColorImage", t_vkCmdClearColorImage, NULL }, \
    { "vulkan-1", "vkCmdClearDepthStencilImage", t_vkCmdClearDepthStencilImage, NULL }, \
    { "vulkan-1", "vkCmdClearAttachments", t_vkCmdClearAttachments, NULL }, \
    { "vulkan-1", "vkCmdResolveImage", t_vkCmdResolveImage, NULL }, \
    { "vulkan-1", "vkCmdSetEvent", t_vkCmdSetEvent, NULL }, \
    { "vulkan-1", "vkCmdResetEvent", t_vkCmdResetEvent, NULL }, \
    { "vulkan-1", "vkCmdWaitEvents", t_vkCmdWaitEvents, NULL }, \
    { "vulkan-1", "vkCmdPipelineBarrier", t_vkCmdPipelineBarrier, NULL }, \
    { "vulkan-1", "vkCmdBeginQuery", t_vkCmdBeginQuery, NULL }, \
    { "vulkan-1", "vkCmdEndQuery", t_vkCmdEndQuery, NULL }, \
    { "vulkan-1", "vkCmdResetQueryPool", t_vkCmdResetQueryPool, NULL }, \
    { "vulkan-1", "vkCmdWriteTimestamp", t_vkCmdWriteTimestamp, NULL }, \
    { "vulkan-1", "vkCmdCopyQueryPoolResults", t_vkCmdCopyQueryPoolResults, NULL }, \
    { "vulkan-1", "vkCmdPushConstants", t_vkCmdPushConstants, NULL }, \
    { "vulkan-1", "vkCmdBeginRenderPass", t_vkCmdBeginRenderPass, NULL }, \
    { "vulkan-1", "vkCmdNextSubpass", t_vkCmdNextSubpass, NULL }, \
    { "vulkan-1", "vkCmdEndRenderPass", t_vkCmdEndRenderPass, NULL }, \
    { "vulkan-1", "vkCmdExecuteCommands", t_vkCmdExecuteCommands, NULL }, \
    { "vulkan-1", "vkEnumerateInstanceVersion", h_vkEnumerateInstanceVersion, NULL }, \
    { "vulkan-1", "vkBindBufferMemory2", t_vkBindBufferMemory2, NULL }, \
    { "vulkan-1", "vkBindImageMemory2", h_vkBindImageMemory2, NULL }, \
    { "vulkan-1", "vkGetDeviceGroupPeerMemoryFeatures", t_vkGetDeviceGroupPeerMemoryFeatures, NULL }, \
    { "vulkan-1", "vkCmdSetDeviceMask", t_vkCmdSetDeviceMask, NULL }, \
    { "vulkan-1", "vkCmdDispatchBase", t_vkCmdDispatchBase, NULL }, \
    { "vulkan-1", "vkEnumeratePhysicalDeviceGroups", t_vkEnumeratePhysicalDeviceGroups, NULL }, \
    { "vulkan-1", "vkGetImageMemoryRequirements2", t_vkGetImageMemoryRequirements2, NULL }, \
    { "vulkan-1", "vkGetBufferMemoryRequirements2", t_vkGetBufferMemoryRequirements2, NULL }, \
    { "vulkan-1", "vkGetImageSparseMemoryRequirements2", t_vkGetImageSparseMemoryRequirements2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceFeatures2", h_vkGetPhysicalDeviceFeatures2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceProperties2", t_vkGetPhysicalDeviceProperties2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceFormatProperties2", t_vkGetPhysicalDeviceFormatProperties2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceImageFormatProperties2", t_vkGetPhysicalDeviceImageFormatProperties2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceQueueFamilyProperties2", t_vkGetPhysicalDeviceQueueFamilyProperties2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceMemoryProperties2", t_vkGetPhysicalDeviceMemoryProperties2, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSparseImageFormatProperties2", t_vkGetPhysicalDeviceSparseImageFormatProperties2, NULL }, \
    { "vulkan-1", "vkTrimCommandPool", t_vkTrimCommandPool, NULL }, \
    { "vulkan-1", "vkGetDeviceQueue2", h_vkGetDeviceQueue2, NULL }, \
    { "vulkan-1", "vkCreateSamplerYcbcrConversion", t_vkCreateSamplerYcbcrConversion, NULL }, \
    { "vulkan-1", "vkDestroySamplerYcbcrConversion", t_vkDestroySamplerYcbcrConversion, NULL }, \
    { "vulkan-1", "vkCreateDescriptorUpdateTemplate", t_vkCreateDescriptorUpdateTemplate, NULL }, \
    { "vulkan-1", "vkDestroyDescriptorUpdateTemplate", t_vkDestroyDescriptorUpdateTemplate, NULL }, \
    { "vulkan-1", "vkUpdateDescriptorSetWithTemplate", t_vkUpdateDescriptorSetWithTemplate, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceExternalBufferProperties", t_vkGetPhysicalDeviceExternalBufferProperties, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceExternalFenceProperties", t_vkGetPhysicalDeviceExternalFenceProperties, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceExternalSemaphoreProperties", t_vkGetPhysicalDeviceExternalSemaphoreProperties, NULL }, \
    { "vulkan-1", "vkGetDescriptorSetLayoutSupport", t_vkGetDescriptorSetLayoutSupport, NULL }, \
    { "vulkan-1", "vkCmdDrawIndirectCount", t_vkCmdDrawIndirectCount, NULL }, \
    { "vulkan-1", "vkCmdDrawIndexedIndirectCount", t_vkCmdDrawIndexedIndirectCount, NULL }, \
    { "vulkan-1", "vkCreateRenderPass2", t_vkCreateRenderPass2, NULL }, \
    { "vulkan-1", "vkCmdBeginRenderPass2", t_vkCmdBeginRenderPass2, NULL }, \
    { "vulkan-1", "vkCmdNextSubpass2", t_vkCmdNextSubpass2, NULL }, \
    { "vulkan-1", "vkCmdEndRenderPass2", t_vkCmdEndRenderPass2, NULL }, \
    { "vulkan-1", "vkResetQueryPool", t_vkResetQueryPool, NULL }, \
    { "vulkan-1", "vkGetSemaphoreCounterValue", t_vkGetSemaphoreCounterValue, NULL }, \
    { "vulkan-1", "vkWaitSemaphores", t_vkWaitSemaphores, NULL }, \
    { "vulkan-1", "vkSignalSemaphore", t_vkSignalSemaphore, NULL }, \
    { "vulkan-1", "vkGetBufferDeviceAddress", t_vkGetBufferDeviceAddress, NULL }, \
    { "vulkan-1", "vkGetBufferOpaqueCaptureAddress", t_vkGetBufferOpaqueCaptureAddress, NULL }, \
    { "vulkan-1", "vkGetDeviceMemoryOpaqueCaptureAddress", t_vkGetDeviceMemoryOpaqueCaptureAddress, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceToolProperties", t_vkGetPhysicalDeviceToolProperties, NULL }, \
    { "vulkan-1", "vkCreatePrivateDataSlot", t_vkCreatePrivateDataSlot, NULL }, \
    { "vulkan-1", "vkDestroyPrivateDataSlot", t_vkDestroyPrivateDataSlot, NULL }, \
    { "vulkan-1", "vkSetPrivateData", t_vkSetPrivateData, NULL }, \
    { "vulkan-1", "vkGetPrivateData", t_vkGetPrivateData, NULL }, \
    { "vulkan-1", "vkCmdSetEvent2", t_vkCmdSetEvent2, NULL }, \
    { "vulkan-1", "vkCmdResetEvent2", t_vkCmdResetEvent2, NULL }, \
    { "vulkan-1", "vkCmdWaitEvents2", t_vkCmdWaitEvents2, NULL }, \
    { "vulkan-1", "vkCmdPipelineBarrier2", t_vkCmdPipelineBarrier2, NULL }, \
    { "vulkan-1", "vkCmdWriteTimestamp2", t_vkCmdWriteTimestamp2, NULL }, \
    { "vulkan-1", "vkQueueSubmit2", h_vkQueueSubmit2, NULL }, \
    { "vulkan-1", "vkCmdCopyBuffer2", t_vkCmdCopyBuffer2, NULL }, \
    { "vulkan-1", "vkCmdCopyImage2", t_vkCmdCopyImage2, NULL }, \
    { "vulkan-1", "vkCmdCopyBufferToImage2", t_vkCmdCopyBufferToImage2, NULL }, \
    { "vulkan-1", "vkCmdCopyImageToBuffer2", t_vkCmdCopyImageToBuffer2, NULL }, \
    { "vulkan-1", "vkCmdBlitImage2", t_vkCmdBlitImage2, NULL }, \
    { "vulkan-1", "vkCmdResolveImage2", t_vkCmdResolveImage2, NULL }, \
    { "vulkan-1", "vkCmdBeginRendering", t_vkCmdBeginRendering, NULL }, \
    { "vulkan-1", "vkCmdEndRendering", t_vkCmdEndRendering, NULL }, \
    { "vulkan-1", "vkCmdSetCullMode", t_vkCmdSetCullMode, NULL }, \
    { "vulkan-1", "vkCmdSetFrontFace", t_vkCmdSetFrontFace, NULL }, \
    { "vulkan-1", "vkCmdSetPrimitiveTopology", t_vkCmdSetPrimitiveTopology, NULL }, \
    { "vulkan-1", "vkCmdSetViewportWithCount", t_vkCmdSetViewportWithCount, NULL }, \
    { "vulkan-1", "vkCmdSetScissorWithCount", t_vkCmdSetScissorWithCount, NULL }, \
    { "vulkan-1", "vkCmdBindVertexBuffers2", t_vkCmdBindVertexBuffers2, NULL }, \
    { "vulkan-1", "vkCmdSetDepthTestEnable", t_vkCmdSetDepthTestEnable, NULL }, \
    { "vulkan-1", "vkCmdSetDepthWriteEnable", t_vkCmdSetDepthWriteEnable, NULL }, \
    { "vulkan-1", "vkCmdSetDepthCompareOp", t_vkCmdSetDepthCompareOp, NULL }, \
    { "vulkan-1", "vkCmdSetDepthBoundsTestEnable", t_vkCmdSetDepthBoundsTestEnable, NULL }, \
    { "vulkan-1", "vkCmdSetStencilTestEnable", t_vkCmdSetStencilTestEnable, NULL }, \
    { "vulkan-1", "vkCmdSetStencilOp", t_vkCmdSetStencilOp, NULL }, \
    { "vulkan-1", "vkCmdSetRasterizerDiscardEnable", t_vkCmdSetRasterizerDiscardEnable, NULL }, \
    { "vulkan-1", "vkCmdSetDepthBiasEnable", t_vkCmdSetDepthBiasEnable, NULL }, \
    { "vulkan-1", "vkCmdSetPrimitiveRestartEnable", t_vkCmdSetPrimitiveRestartEnable, NULL }, \
    { "vulkan-1", "vkGetDeviceBufferMemoryRequirements", t_vkGetDeviceBufferMemoryRequirements, NULL }, \
    { "vulkan-1", "vkGetDeviceImageMemoryRequirements", t_vkGetDeviceImageMemoryRequirements, NULL }, \
    { "vulkan-1", "vkGetDeviceImageSparseMemoryRequirements", t_vkGetDeviceImageSparseMemoryRequirements, NULL }, \
    { "vulkan-1", "vkDestroySurfaceKHR", h_vkDestroySurfaceKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSurfaceSupportKHR", h_vkGetPhysicalDeviceSurfaceSupportKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", h_vkGetPhysicalDeviceSurfaceCapabilitiesKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSurfaceFormatsKHR", h_vkGetPhysicalDeviceSurfaceFormatsKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSurfacePresentModesKHR", h_vkGetPhysicalDeviceSurfacePresentModesKHR, NULL }, \
    { "vulkan-1", "vkCreateSwapchainKHR", h_vkCreateSwapchainKHR, NULL }, \
    { "vulkan-1", "vkDestroySwapchainKHR", h_vkDestroySwapchainKHR, NULL }, \
    { "vulkan-1", "vkGetSwapchainImagesKHR", h_vkGetSwapchainImagesKHR, NULL }, \
    { "vulkan-1", "vkAcquireNextImageKHR", h_vkAcquireNextImageKHR, NULL }, \
    { "vulkan-1", "vkQueuePresentKHR", h_vkQueuePresentKHR, NULL }, \
    { "vulkan-1", "vkGetDeviceGroupPresentCapabilitiesKHR", h_vkGetDeviceGroupPresentCapabilitiesKHR, NULL }, \
    { "vulkan-1", "vkGetDeviceGroupSurfacePresentModesKHR", h_vkGetDeviceGroupSurfacePresentModesKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDevicePresentRectanglesKHR", h_vkGetPhysicalDevicePresentRectanglesKHR, NULL }, \
    { "vulkan-1", "vkAcquireNextImage2KHR", h_vkAcquireNextImage2KHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceDisplayPropertiesKHR", t_vkGetPhysicalDeviceDisplayPropertiesKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceDisplayPlanePropertiesKHR", t_vkGetPhysicalDeviceDisplayPlanePropertiesKHR, NULL }, \
    { "vulkan-1", "vkGetDisplayPlaneSupportedDisplaysKHR", t_vkGetDisplayPlaneSupportedDisplaysKHR, NULL }, \
    { "vulkan-1", "vkGetDisplayModePropertiesKHR", t_vkGetDisplayModePropertiesKHR, NULL }, \
    { "vulkan-1", "vkCreateDisplayModeKHR", t_vkCreateDisplayModeKHR, NULL }, \
    { "vulkan-1", "vkGetDisplayPlaneCapabilitiesKHR", t_vkGetDisplayPlaneCapabilitiesKHR, NULL }, \
    { "vulkan-1", "vkCreateWin32SurfaceKHR", h_vkCreateWin32SurfaceKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceWin32PresentationSupportKHR", h_vkGetPhysicalDeviceWin32PresentationSupportKHR, NULL }, \
    { "vkext", "vkCreateDebugReportCallbackEXT", h_vkCreateDebugReportCallbackEXT, NULL }, \
    { "vkext", "vkDestroyDebugReportCallbackEXT", h_vkDestroyDebugReportCallbackEXT, NULL }, \
    { "vkext", "vkDebugReportMessageEXT", t_vkDebugReportMessageEXT, NULL }, \
    { "vkext", "vkDebugMarkerSetObjectTagEXT", t_vkDebugMarkerSetObjectTagEXT, NULL }, \
    { "vkext", "vkDebugMarkerSetObjectNameEXT", t_vkDebugMarkerSetObjectNameEXT, NULL }, \
    { "vkext", "vkCmdDebugMarkerBeginEXT", t_vkCmdDebugMarkerBeginEXT, NULL }, \
    { "vkext", "vkCmdDebugMarkerEndEXT", t_vkCmdDebugMarkerEndEXT, NULL }, \
    { "vkext", "vkCmdDebugMarkerInsertEXT", t_vkCmdDebugMarkerInsertEXT, NULL }, \
    { "vkext", "vkGetPhysicalDeviceVideoCapabilitiesKHR", t_vkGetPhysicalDeviceVideoCapabilitiesKHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceVideoFormatPropertiesKHR", t_vkGetPhysicalDeviceVideoFormatPropertiesKHR, NULL }, \
    { "vkext", "vkCreateVideoSessionKHR", t_vkCreateVideoSessionKHR, NULL }, \
    { "vkext", "vkDestroyVideoSessionKHR", t_vkDestroyVideoSessionKHR, NULL }, \
    { "vkext", "vkGetVideoSessionMemoryRequirementsKHR", t_vkGetVideoSessionMemoryRequirementsKHR, NULL }, \
    { "vkext", "vkBindVideoSessionMemoryKHR", t_vkBindVideoSessionMemoryKHR, NULL }, \
    { "vkext", "vkCreateVideoSessionParametersKHR", t_vkCreateVideoSessionParametersKHR, NULL }, \
    { "vkext", "vkUpdateVideoSessionParametersKHR", t_vkUpdateVideoSessionParametersKHR, NULL }, \
    { "vkext", "vkDestroyVideoSessionParametersKHR", t_vkDestroyVideoSessionParametersKHR, NULL }, \
    { "vkext", "vkCmdBeginVideoCodingKHR", t_vkCmdBeginVideoCodingKHR, NULL }, \
    { "vkext", "vkCmdEndVideoCodingKHR", t_vkCmdEndVideoCodingKHR, NULL }, \
    { "vkext", "vkCmdControlVideoCodingKHR", t_vkCmdControlVideoCodingKHR, NULL }, \
    { "vkext", "vkCmdDecodeVideoKHR", t_vkCmdDecodeVideoKHR, NULL }, \
    { "vkext", "vkCmdBindTransformFeedbackBuffersEXT", t_vkCmdBindTransformFeedbackBuffersEXT, NULL }, \
    { "vkext", "vkCmdBeginTransformFeedbackEXT", t_vkCmdBeginTransformFeedbackEXT, NULL }, \
    { "vkext", "vkCmdEndTransformFeedbackEXT", t_vkCmdEndTransformFeedbackEXT, NULL }, \
    { "vkext", "vkCmdBeginQueryIndexedEXT", t_vkCmdBeginQueryIndexedEXT, NULL }, \
    { "vkext", "vkCmdEndQueryIndexedEXT", t_vkCmdEndQueryIndexedEXT, NULL }, \
    { "vkext", "vkCmdDrawIndirectByteCountEXT", t_vkCmdDrawIndirectByteCountEXT, NULL }, \
    { "vkext", "vkCreateCuModuleNVX", t_vkCreateCuModuleNVX, NULL }, \
    { "vkext", "vkCreateCuFunctionNVX", t_vkCreateCuFunctionNVX, NULL }, \
    { "vkext", "vkDestroyCuModuleNVX", t_vkDestroyCuModuleNVX, NULL }, \
    { "vkext", "vkDestroyCuFunctionNVX", t_vkDestroyCuFunctionNVX, NULL }, \
    { "vkext", "vkCmdCuLaunchKernelNVX", t_vkCmdCuLaunchKernelNVX, NULL }, \
    { "vkext", "vkGetImageViewHandleNVX", t_vkGetImageViewHandleNVX, NULL }, \
    { "vkext", "vkGetImageViewAddressNVX", t_vkGetImageViewAddressNVX, NULL }, \
    { "vkext", "vkCmdDrawIndirectCountAMD", t_vkCmdDrawIndirectCountAMD, NULL }, \
    { "vkext", "vkCmdDrawIndexedIndirectCountAMD", t_vkCmdDrawIndexedIndirectCountAMD, NULL }, \
    { "vkext", "vkGetShaderInfoAMD", t_vkGetShaderInfoAMD, NULL }, \
    { "vkext", "vkCmdBeginRenderingKHR", t_vkCmdBeginRenderingKHR, NULL }, \
    { "vkext", "vkCmdEndRenderingKHR", t_vkCmdEndRenderingKHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceExternalImageFormatPropertiesNV", t_vkGetPhysicalDeviceExternalImageFormatPropertiesNV, NULL }, \
    { "vkext", "vkGetPhysicalDeviceFeatures2KHR", h_vkGetPhysicalDeviceFeatures2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceProperties2KHR", t_vkGetPhysicalDeviceProperties2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceFormatProperties2KHR", t_vkGetPhysicalDeviceFormatProperties2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceImageFormatProperties2KHR", t_vkGetPhysicalDeviceImageFormatProperties2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceQueueFamilyProperties2KHR", t_vkGetPhysicalDeviceQueueFamilyProperties2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceMemoryProperties2KHR", t_vkGetPhysicalDeviceMemoryProperties2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceSparseImageFormatProperties2KHR", t_vkGetPhysicalDeviceSparseImageFormatProperties2KHR, NULL }, \
    { "vkext", "vkGetDeviceGroupPeerMemoryFeaturesKHR", t_vkGetDeviceGroupPeerMemoryFeaturesKHR, NULL }, \
    { "vkext", "vkCmdSetDeviceMaskKHR", t_vkCmdSetDeviceMaskKHR, NULL }, \
    { "vkext", "vkCmdDispatchBaseKHR", t_vkCmdDispatchBaseKHR, NULL }, \
    { "vkext", "vkTrimCommandPoolKHR", t_vkTrimCommandPoolKHR, NULL }, \
    { "vkext", "vkEnumeratePhysicalDeviceGroupsKHR", t_vkEnumeratePhysicalDeviceGroupsKHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceExternalBufferPropertiesKHR", t_vkGetPhysicalDeviceExternalBufferPropertiesKHR, NULL }, \
    { "vkext", "vkGetMemoryFdKHR", t_vkGetMemoryFdKHR, NULL }, \
    { "vkext", "vkGetMemoryFdPropertiesKHR", t_vkGetMemoryFdPropertiesKHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceExternalSemaphorePropertiesKHR", t_vkGetPhysicalDeviceExternalSemaphorePropertiesKHR, NULL }, \
    { "vkext", "vkImportSemaphoreWin32HandleKHR", t_vkImportSemaphoreWin32HandleKHR, NULL }, \
    { "vkext", "vkImportSemaphoreFdKHR", t_vkImportSemaphoreFdKHR, NULL }, \
    { "vkext", "vkGetSemaphoreFdKHR", t_vkGetSemaphoreFdKHR, NULL }, \
    { "vkext", "vkCmdPushDescriptorSetKHR", t_vkCmdPushDescriptorSetKHR, NULL }, \
    { "vkext", "vkCmdPushDescriptorSetWithTemplateKHR", t_vkCmdPushDescriptorSetWithTemplateKHR, NULL }, \
    { "vkext", "vkCmdBeginConditionalRenderingEXT", t_vkCmdBeginConditionalRenderingEXT, NULL }, \
    { "vkext", "vkCmdEndConditionalRenderingEXT", t_vkCmdEndConditionalRenderingEXT, NULL }, \
    { "vkext", "vkCreateDescriptorUpdateTemplateKHR", t_vkCreateDescriptorUpdateTemplateKHR, NULL }, \
    { "vkext", "vkDestroyDescriptorUpdateTemplateKHR", t_vkDestroyDescriptorUpdateTemplateKHR, NULL }, \
    { "vkext", "vkUpdateDescriptorSetWithTemplateKHR", t_vkUpdateDescriptorSetWithTemplateKHR, NULL }, \
    { "vkext", "vkCmdSetViewportWScalingNV", t_vkCmdSetViewportWScalingNV, NULL }, \
    { "vkext", "vkReleaseDisplayEXT", t_vkReleaseDisplayEXT, NULL }, \
    { "vkext", "vkDisplayPowerControlEXT", t_vkDisplayPowerControlEXT, NULL }, \
    { "vkext", "vkRegisterDeviceEventEXT", t_vkRegisterDeviceEventEXT, NULL }, \
    { "vkext", "vkRegisterDisplayEventEXT", t_vkRegisterDisplayEventEXT, NULL }, \
    { "vkext", "vkCmdSetDiscardRectangleEXT", t_vkCmdSetDiscardRectangleEXT, NULL }, \
    { "vkext", "vkCmdSetDiscardRectangleEnableEXT", t_vkCmdSetDiscardRectangleEnableEXT, NULL }, \
    { "vkext", "vkCmdSetDiscardRectangleModeEXT", t_vkCmdSetDiscardRectangleModeEXT, NULL }, \
    { "vkext", "vkCreateRenderPass2KHR", t_vkCreateRenderPass2KHR, NULL }, \
    { "vkext", "vkCmdBeginRenderPass2KHR", t_vkCmdBeginRenderPass2KHR, NULL }, \
    { "vkext", "vkCmdNextSubpass2KHR", t_vkCmdNextSubpass2KHR, NULL }, \
    { "vkext", "vkCmdEndRenderPass2KHR", t_vkCmdEndRenderPass2KHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceExternalFencePropertiesKHR", t_vkGetPhysicalDeviceExternalFencePropertiesKHR, NULL }, \
    { "vkext", "vkImportFenceWin32HandleKHR", t_vkImportFenceWin32HandleKHR, NULL }, \
    { "vkext", "vkImportFenceFdKHR", t_vkImportFenceFdKHR, NULL }, \
    { "vkext", "vkGetFenceFdKHR", t_vkGetFenceFdKHR, NULL }, \
    { "vkext", "vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR", t_vkEnumeratePhysicalDeviceQueueFamilyPerformanceQueryCountersKHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR", t_vkGetPhysicalDeviceQueueFamilyPerformanceQueryPassesKHR, NULL }, \
    { "vkext", "vkAcquireProfilingLockKHR", t_vkAcquireProfilingLockKHR, NULL }, \
    { "vkext", "vkReleaseProfilingLockKHR", t_vkReleaseProfilingLockKHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSurfaceCapabilities2KHR", h_vkGetPhysicalDeviceSurfaceCapabilities2KHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceSurfaceFormats2KHR", h_vkGetPhysicalDeviceSurfaceFormats2KHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceDisplayProperties2KHR", t_vkGetPhysicalDeviceDisplayProperties2KHR, NULL }, \
    { "vulkan-1", "vkGetPhysicalDeviceDisplayPlaneProperties2KHR", t_vkGetPhysicalDeviceDisplayPlaneProperties2KHR, NULL }, \
    { "vulkan-1", "vkGetDisplayModeProperties2KHR", t_vkGetDisplayModeProperties2KHR, NULL }, \
    { "vulkan-1", "vkGetDisplayPlaneCapabilities2KHR", t_vkGetDisplayPlaneCapabilities2KHR, NULL }, \
    { "vkext", "vkSetDebugUtilsObjectNameEXT", t_vkSetDebugUtilsObjectNameEXT, NULL }, \
    { "vkext", "vkSetDebugUtilsObjectTagEXT", t_vkSetDebugUtilsObjectTagEXT, NULL }, \
    { "vkext", "vkQueueBeginDebugUtilsLabelEXT", t_vkQueueBeginDebugUtilsLabelEXT, NULL }, \
    { "vkext", "vkQueueEndDebugUtilsLabelEXT", t_vkQueueEndDebugUtilsLabelEXT, NULL }, \
    { "vkext", "vkQueueInsertDebugUtilsLabelEXT", t_vkQueueInsertDebugUtilsLabelEXT, NULL }, \
    { "vkext", "vkCmdBeginDebugUtilsLabelEXT", t_vkCmdBeginDebugUtilsLabelEXT, NULL }, \
    { "vkext", "vkCmdEndDebugUtilsLabelEXT", t_vkCmdEndDebugUtilsLabelEXT, NULL }, \
    { "vkext", "vkCmdInsertDebugUtilsLabelEXT", t_vkCmdInsertDebugUtilsLabelEXT, NULL }, \
    { "vkext", "vkCreateDebugUtilsMessengerEXT", h_vkCreateDebugUtilsMessengerEXT, NULL }, \
    { "vkext", "vkDestroyDebugUtilsMessengerEXT", h_vkDestroyDebugUtilsMessengerEXT, NULL }, \
    { "vkext", "vkSubmitDebugUtilsMessageEXT", t_vkSubmitDebugUtilsMessageEXT, NULL }, \
    { "vkext", "vkCmdSetSampleLocationsEXT", t_vkCmdSetSampleLocationsEXT, NULL }, \
    { "vkext", "vkGetPhysicalDeviceMultisamplePropertiesEXT", t_vkGetPhysicalDeviceMultisamplePropertiesEXT, NULL }, \
    { "vkext", "vkGetImageMemoryRequirements2KHR", t_vkGetImageMemoryRequirements2KHR, NULL }, \
    { "vkext", "vkGetBufferMemoryRequirements2KHR", t_vkGetBufferMemoryRequirements2KHR, NULL }, \
    { "vkext", "vkGetImageSparseMemoryRequirements2KHR", t_vkGetImageSparseMemoryRequirements2KHR, NULL }, \
    { "vkext", "vkCreateAccelerationStructureKHR", t_vkCreateAccelerationStructureKHR, NULL }, \
    { "vkext", "vkDestroyAccelerationStructureKHR", t_vkDestroyAccelerationStructureKHR, NULL }, \
    { "vkext", "vkCmdBuildAccelerationStructuresKHR", t_vkCmdBuildAccelerationStructuresKHR, NULL }, \
    { "vkext", "vkCmdBuildAccelerationStructuresIndirectKHR", t_vkCmdBuildAccelerationStructuresIndirectKHR, NULL }, \
    { "vkext", "vkBuildAccelerationStructuresKHR", t_vkBuildAccelerationStructuresKHR, NULL }, \
    { "vkext", "vkCopyAccelerationStructureKHR", t_vkCopyAccelerationStructureKHR, NULL }, \
    { "vkext", "vkCopyAccelerationStructureToMemoryKHR", t_vkCopyAccelerationStructureToMemoryKHR, NULL }, \
    { "vkext", "vkCopyMemoryToAccelerationStructureKHR", t_vkCopyMemoryToAccelerationStructureKHR, NULL }, \
    { "vkext", "vkWriteAccelerationStructuresPropertiesKHR", t_vkWriteAccelerationStructuresPropertiesKHR, NULL }, \
    { "vkext", "vkCmdCopyAccelerationStructureKHR", t_vkCmdCopyAccelerationStructureKHR, NULL }, \
    { "vkext", "vkCmdCopyAccelerationStructureToMemoryKHR", t_vkCmdCopyAccelerationStructureToMemoryKHR, NULL }, \
    { "vkext", "vkCmdCopyMemoryToAccelerationStructureKHR", t_vkCmdCopyMemoryToAccelerationStructureKHR, NULL }, \
    { "vkext", "vkGetAccelerationStructureDeviceAddressKHR", t_vkGetAccelerationStructureDeviceAddressKHR, NULL }, \
    { "vkext", "vkCmdWriteAccelerationStructuresPropertiesKHR", t_vkCmdWriteAccelerationStructuresPropertiesKHR, NULL }, \
    { "vkext", "vkGetDeviceAccelerationStructureCompatibilityKHR", t_vkGetDeviceAccelerationStructureCompatibilityKHR, NULL }, \
    { "vkext", "vkGetAccelerationStructureBuildSizesKHR", t_vkGetAccelerationStructureBuildSizesKHR, NULL }, \
    { "vkext", "vkCmdTraceRaysKHR", t_vkCmdTraceRaysKHR, NULL }, \
    { "vkext", "vkCreateRayTracingPipelinesKHR", t_vkCreateRayTracingPipelinesKHR, NULL }, \
    { "vkext", "vkGetRayTracingShaderGroupHandlesKHR", t_vkGetRayTracingShaderGroupHandlesKHR, NULL }, \
    { "vkext", "vkGetRayTracingCaptureReplayShaderGroupHandlesKHR", t_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR, NULL }, \
    { "vkext", "vkCmdTraceRaysIndirectKHR", t_vkCmdTraceRaysIndirectKHR, NULL }, \
    { "vkext", "vkGetRayTracingShaderGroupStackSizeKHR", t_vkGetRayTracingShaderGroupStackSizeKHR, NULL }, \
    { "vkext", "vkCmdSetRayTracingPipelineStackSizeKHR", t_vkCmdSetRayTracingPipelineStackSizeKHR, NULL }, \
    { "vkext", "vkCreateSamplerYcbcrConversionKHR", t_vkCreateSamplerYcbcrConversionKHR, NULL }, \
    { "vkext", "vkDestroySamplerYcbcrConversionKHR", t_vkDestroySamplerYcbcrConversionKHR, NULL }, \
    { "vkext", "vkBindBufferMemory2KHR", t_vkBindBufferMemory2KHR, NULL }, \
    { "vkext", "vkBindImageMemory2KHR", h_vkBindImageMemory2KHR, NULL }, \
    { "vkext", "vkGetImageDrmFormatModifierPropertiesEXT", t_vkGetImageDrmFormatModifierPropertiesEXT, NULL }, \
    { "vkext", "vkCreateValidationCacheEXT", t_vkCreateValidationCacheEXT, NULL }, \
    { "vkext", "vkDestroyValidationCacheEXT", t_vkDestroyValidationCacheEXT, NULL }, \
    { "vkext", "vkMergeValidationCachesEXT", t_vkMergeValidationCachesEXT, NULL }, \
    { "vkext", "vkGetValidationCacheDataEXT", t_vkGetValidationCacheDataEXT, NULL }, \
    { "vkext", "vkCmdBindShadingRateImageNV", t_vkCmdBindShadingRateImageNV, NULL }, \
    { "vkext", "vkCmdSetViewportShadingRatePaletteNV", t_vkCmdSetViewportShadingRatePaletteNV, NULL }, \
    { "vkext", "vkCmdSetCoarseSampleOrderNV", t_vkCmdSetCoarseSampleOrderNV, NULL }, \
    { "vkext", "vkCreateAccelerationStructureNV", t_vkCreateAccelerationStructureNV, NULL }, \
    { "vkext", "vkDestroyAccelerationStructureNV", t_vkDestroyAccelerationStructureNV, NULL }, \
    { "vkext", "vkGetAccelerationStructureMemoryRequirementsNV", t_vkGetAccelerationStructureMemoryRequirementsNV, NULL }, \
    { "vkext", "vkBindAccelerationStructureMemoryNV", t_vkBindAccelerationStructureMemoryNV, NULL }, \
    { "vkext", "vkCmdBuildAccelerationStructureNV", t_vkCmdBuildAccelerationStructureNV, NULL }, \
    { "vkext", "vkCmdCopyAccelerationStructureNV", t_vkCmdCopyAccelerationStructureNV, NULL }, \
    { "vkext", "vkCmdTraceRaysNV", t_vkCmdTraceRaysNV, NULL }, \
    { "vkext", "vkCreateRayTracingPipelinesNV", t_vkCreateRayTracingPipelinesNV, NULL }, \
    { "vkext", "vkGetRayTracingShaderGroupHandlesNV", t_vkGetRayTracingShaderGroupHandlesNV, NULL }, \
    { "vkext", "vkGetAccelerationStructureHandleNV", t_vkGetAccelerationStructureHandleNV, NULL }, \
    { "vkext", "vkCmdWriteAccelerationStructuresPropertiesNV", t_vkCmdWriteAccelerationStructuresPropertiesNV, NULL }, \
    { "vkext", "vkCompileDeferredNV", t_vkCompileDeferredNV, NULL }, \
    { "vkext", "vkGetDescriptorSetLayoutSupportKHR", t_vkGetDescriptorSetLayoutSupportKHR, NULL }, \
    { "vkext", "vkCmdDrawIndirectCountKHR", t_vkCmdDrawIndirectCountKHR, NULL }, \
    { "vkext", "vkCmdDrawIndexedIndirectCountKHR", t_vkCmdDrawIndexedIndirectCountKHR, NULL }, \
    { "vkext", "vkGetMemoryHostPointerPropertiesEXT", t_vkGetMemoryHostPointerPropertiesEXT, NULL }, \
    { "vkext", "vkCmdWriteBufferMarkerAMD", t_vkCmdWriteBufferMarkerAMD, NULL }, \
    { "vkext", "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT", t_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT, NULL }, \
    { "vkext", "vkGetCalibratedTimestampsEXT", t_vkGetCalibratedTimestampsEXT, NULL }, \
    { "vkext", "vkCmdDrawMeshTasksNV", t_vkCmdDrawMeshTasksNV, NULL }, \
    { "vkext", "vkCmdDrawMeshTasksIndirectNV", t_vkCmdDrawMeshTasksIndirectNV, NULL }, \
    { "vkext", "vkCmdDrawMeshTasksIndirectCountNV", t_vkCmdDrawMeshTasksIndirectCountNV, NULL }, \
    { "vkext", "vkCmdSetExclusiveScissorEnableNV", t_vkCmdSetExclusiveScissorEnableNV, NULL }, \
    { "vkext", "vkCmdSetExclusiveScissorNV", t_vkCmdSetExclusiveScissorNV, NULL }, \
    { "vkext", "vkCmdSetCheckpointNV", t_vkCmdSetCheckpointNV, NULL }, \
    { "vkext", "vkGetQueueCheckpointDataNV", t_vkGetQueueCheckpointDataNV, NULL }, \
    { "vkext", "vkGetSemaphoreCounterValueKHR", t_vkGetSemaphoreCounterValueKHR, NULL }, \
    { "vkext", "vkWaitSemaphoresKHR", t_vkWaitSemaphoresKHR, NULL }, \
    { "vkext", "vkSignalSemaphoreKHR", t_vkSignalSemaphoreKHR, NULL }, \
    { "vkext", "vkInitializePerformanceApiINTEL", t_vkInitializePerformanceApiINTEL, NULL }, \
    { "vkext", "vkUninitializePerformanceApiINTEL", t_vkUninitializePerformanceApiINTEL, NULL }, \
    { "vkext", "vkCmdSetPerformanceMarkerINTEL", t_vkCmdSetPerformanceMarkerINTEL, NULL }, \
    { "vkext", "vkCmdSetPerformanceStreamMarkerINTEL", t_vkCmdSetPerformanceStreamMarkerINTEL, NULL }, \
    { "vkext", "vkCmdSetPerformanceOverrideINTEL", t_vkCmdSetPerformanceOverrideINTEL, NULL }, \
    { "vkext", "vkAcquirePerformanceConfigurationINTEL", t_vkAcquirePerformanceConfigurationINTEL, NULL }, \
    { "vkext", "vkReleasePerformanceConfigurationINTEL", t_vkReleasePerformanceConfigurationINTEL, NULL }, \
    { "vkext", "vkQueueSetPerformanceConfigurationINTEL", t_vkQueueSetPerformanceConfigurationINTEL, NULL }, \
    { "vkext", "vkGetPerformanceParameterINTEL", t_vkGetPerformanceParameterINTEL, NULL }, \
    { "vkext", "vkGetPhysicalDeviceFragmentShadingRatesKHR", t_vkGetPhysicalDeviceFragmentShadingRatesKHR, NULL }, \
    { "vkext", "vkCmdSetFragmentShadingRateKHR", t_vkCmdSetFragmentShadingRateKHR, NULL }, \
    { "vkext", "vkGetBufferDeviceAddressEXT", t_vkGetBufferDeviceAddressEXT, NULL }, \
    { "vkext", "vkGetPhysicalDeviceToolPropertiesEXT", t_vkGetPhysicalDeviceToolPropertiesEXT, NULL }, \
    { "vkext", "vkWaitForPresentKHR", h_vkWaitForPresentKHR, NULL }, \
    { "vkext", "vkGetPhysicalDeviceCooperativeMatrixPropertiesNV", t_vkGetPhysicalDeviceCooperativeMatrixPropertiesNV, NULL }, \
    { "vkext", "vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV", t_vkGetPhysicalDeviceSupportedFramebufferMixedSamplesCombinationsNV, NULL }, \
    { "vkext", "vkGetBufferDeviceAddressKHR", t_vkGetBufferDeviceAddressKHR, NULL }, \
    { "vkext", "vkGetBufferOpaqueCaptureAddressKHR", t_vkGetBufferOpaqueCaptureAddressKHR, NULL }, \
    { "vkext", "vkGetDeviceMemoryOpaqueCaptureAddressKHR", t_vkGetDeviceMemoryOpaqueCaptureAddressKHR, NULL }, \
    { "vkext", "vkCmdSetLineStippleEXT", t_vkCmdSetLineStippleEXT, NULL }, \
    { "vkext", "vkResetQueryPoolEXT", t_vkResetQueryPoolEXT, NULL }, \
    { "vkext", "vkCmdSetCullModeEXT", t_vkCmdSetCullModeEXT, NULL }, \
    { "vkext", "vkCmdSetFrontFaceEXT", t_vkCmdSetFrontFaceEXT, NULL }, \
    { "vkext", "vkCmdSetPrimitiveTopologyEXT", t_vkCmdSetPrimitiveTopologyEXT, NULL }, \
    { "vkext", "vkCmdSetViewportWithCountEXT", t_vkCmdSetViewportWithCountEXT, NULL }, \
    { "vkext", "vkCmdSetScissorWithCountEXT", t_vkCmdSetScissorWithCountEXT, NULL }, \
    { "vkext", "vkCmdBindVertexBuffers2EXT", t_vkCmdBindVertexBuffers2EXT, NULL }, \
    { "vkext", "vkCmdSetDepthTestEnableEXT", t_vkCmdSetDepthTestEnableEXT, NULL }, \
    { "vkext", "vkCmdSetDepthWriteEnableEXT", t_vkCmdSetDepthWriteEnableEXT, NULL }, \
    { "vkext", "vkCmdSetDepthCompareOpEXT", t_vkCmdSetDepthCompareOpEXT, NULL }, \
    { "vkext", "vkCmdSetDepthBoundsTestEnableEXT", t_vkCmdSetDepthBoundsTestEnableEXT, NULL }, \
    { "vkext", "vkCmdSetStencilTestEnableEXT", t_vkCmdSetStencilTestEnableEXT, NULL }, \
    { "vkext", "vkCmdSetStencilOpEXT", t_vkCmdSetStencilOpEXT, NULL }, \
    { "vkext", "vkCreateDeferredOperationKHR", t_vkCreateDeferredOperationKHR, NULL }, \
    { "vkext", "vkDestroyDeferredOperationKHR", t_vkDestroyDeferredOperationKHR, NULL }, \
    { "vkext", "vkGetDeferredOperationMaxConcurrencyKHR", t_vkGetDeferredOperationMaxConcurrencyKHR, NULL }, \
    { "vkext", "vkGetDeferredOperationResultKHR", t_vkGetDeferredOperationResultKHR, NULL }, \
    { "vkext", "vkDeferredOperationJoinKHR", t_vkDeferredOperationJoinKHR, NULL }, \
    { "vkext", "vkGetPipelineExecutablePropertiesKHR", t_vkGetPipelineExecutablePropertiesKHR, NULL }, \
    { "vkext", "vkGetPipelineExecutableStatisticsKHR", t_vkGetPipelineExecutableStatisticsKHR, NULL }, \
    { "vkext", "vkGetPipelineExecutableInternalRepresentationsKHR", t_vkGetPipelineExecutableInternalRepresentationsKHR, NULL }, \
    { "vkext", "vkCopyMemoryToImageEXT", t_vkCopyMemoryToImageEXT, NULL }, \
    { "vkext", "vkCopyImageToMemoryEXT", t_vkCopyImageToMemoryEXT, NULL }, \
    { "vkext", "vkCopyImageToImageEXT", t_vkCopyImageToImageEXT, NULL }, \
    { "vkext", "vkTransitionImageLayoutEXT", t_vkTransitionImageLayoutEXT, NULL }, \
    { "vkext", "vkGetImageSubresourceLayout2EXT", t_vkGetImageSubresourceLayout2EXT, NULL }, \
    { "vkext", "vkMapMemory2KHR", h_vkMapMemory2KHR, NULL }, \
    { "vkext", "vkUnmapMemory2KHR", t_vkUnmapMemory2KHR, NULL }, \
    { "vkext", "vkGetGeneratedCommandsMemoryRequirementsNV", t_vkGetGeneratedCommandsMemoryRequirementsNV, NULL }, \
    { "vkext", "vkCmdPreprocessGeneratedCommandsNV", t_vkCmdPreprocessGeneratedCommandsNV, NULL }, \
    { "vkext", "vkCmdExecuteGeneratedCommandsNV", t_vkCmdExecuteGeneratedCommandsNV, NULL }, \
    { "vkext", "vkCmdBindPipelineShaderGroupNV", t_vkCmdBindPipelineShaderGroupNV, NULL }, \
    { "vkext", "vkCreateIndirectCommandsLayoutNV", t_vkCreateIndirectCommandsLayoutNV, NULL }, \
    { "vkext", "vkDestroyIndirectCommandsLayoutNV", t_vkDestroyIndirectCommandsLayoutNV, NULL }, \
    { "vkext", "vkCmdSetDepthBias2EXT", t_vkCmdSetDepthBias2EXT, NULL }, \
    { "vkext", "vkAcquireDrmDisplayEXT", t_vkAcquireDrmDisplayEXT, NULL }, \
    { "vkext", "vkGetDrmDisplayEXT", t_vkGetDrmDisplayEXT, NULL }, \
    { "vkext", "vkCreatePrivateDataSlotEXT", t_vkCreatePrivateDataSlotEXT, NULL }, \
    { "vkext", "vkDestroyPrivateDataSlotEXT", t_vkDestroyPrivateDataSlotEXT, NULL }, \
    { "vkext", "vkSetPrivateDataEXT", t_vkSetPrivateDataEXT, NULL }, \
    { "vkext", "vkGetPrivateDataEXT", t_vkGetPrivateDataEXT, NULL }, \
    { "vkext", "vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR", t_vkGetPhysicalDeviceVideoEncodeQualityLevelPropertiesKHR, NULL }, \
    { "vkext", "vkGetEncodedVideoSessionParametersKHR", t_vkGetEncodedVideoSessionParametersKHR, NULL }, \
    { "vkext", "vkCmdEncodeVideoKHR", t_vkCmdEncodeVideoKHR, NULL }, \
    { "vkext", "vkCmdSetEvent2KHR", t_vkCmdSetEvent2KHR, NULL }, \
    { "vkext", "vkCmdResetEvent2KHR", t_vkCmdResetEvent2KHR, NULL }, \
    { "vkext", "vkCmdWaitEvents2KHR", t_vkCmdWaitEvents2KHR, NULL }, \
    { "vkext", "vkCmdPipelineBarrier2KHR", t_vkCmdPipelineBarrier2KHR, NULL }, \
    { "vkext", "vkCmdWriteTimestamp2KHR", t_vkCmdWriteTimestamp2KHR, NULL }, \
    { "vkext", "vkQueueSubmit2KHR", h_vkQueueSubmit2KHR, NULL }, \
    { "vkext", "vkCmdWriteBufferMarker2AMD", t_vkCmdWriteBufferMarker2AMD, NULL }, \
    { "vkext", "vkGetQueueCheckpointData2NV", t_vkGetQueueCheckpointData2NV, NULL }, \
    { "vkext", "vkGetDescriptorSetLayoutSizeEXT", t_vkGetDescriptorSetLayoutSizeEXT, NULL }, \
    { "vkext", "vkGetDescriptorSetLayoutBindingOffsetEXT", t_vkGetDescriptorSetLayoutBindingOffsetEXT, NULL }, \
    { "vkext", "vkGetDescriptorEXT", t_vkGetDescriptorEXT, NULL }, \
    { "vkext", "vkCmdBindDescriptorBuffersEXT", t_vkCmdBindDescriptorBuffersEXT, NULL }, \
    { "vkext", "vkCmdSetDescriptorBufferOffsetsEXT", t_vkCmdSetDescriptorBufferOffsetsEXT, NULL }, \
    { "vkext", "vkCmdBindDescriptorBufferEmbeddedSamplersEXT", t_vkCmdBindDescriptorBufferEmbeddedSamplersEXT, NULL }, \
    { "vkext", "vkGetBufferOpaqueCaptureDescriptorDataEXT", t_vkGetBufferOpaqueCaptureDescriptorDataEXT, NULL }, \
    { "vkext", "vkGetImageOpaqueCaptureDescriptorDataEXT", t_vkGetImageOpaqueCaptureDescriptorDataEXT, NULL }, \
    { "vkext", "vkGetImageViewOpaqueCaptureDescriptorDataEXT", t_vkGetImageViewOpaqueCaptureDescriptorDataEXT, NULL }, \
    { "vkext", "vkGetSamplerOpaqueCaptureDescriptorDataEXT", t_vkGetSamplerOpaqueCaptureDescriptorDataEXT, NULL }, \
    { "vkext", "vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT", t_vkGetAccelerationStructureOpaqueCaptureDescriptorDataEXT, NULL }, \
    { "vkext", "vkCmdSetFragmentShadingRateEnumNV", t_vkCmdSetFragmentShadingRateEnumNV, NULL }, \
    { "vkext", "vkCmdDrawMeshTasksEXT", t_vkCmdDrawMeshTasksEXT, NULL }, \
    { "vkext", "vkCmdDrawMeshTasksIndirectEXT", t_vkCmdDrawMeshTasksIndirectEXT, NULL }, \
    { "vkext", "vkCmdDrawMeshTasksIndirectCountEXT", t_vkCmdDrawMeshTasksIndirectCountEXT, NULL }, \
    { "vkext", "vkCmdCopyBuffer2KHR", t_vkCmdCopyBuffer2KHR, NULL }, \
    { "vkext", "vkCmdCopyImage2KHR", t_vkCmdCopyImage2KHR, NULL }, \
    { "vkext", "vkCmdCopyBufferToImage2KHR", t_vkCmdCopyBufferToImage2KHR, NULL }, \
    { "vkext", "vkCmdCopyImageToBuffer2KHR", t_vkCmdCopyImageToBuffer2KHR, NULL }, \
    { "vkext", "vkCmdBlitImage2KHR", t_vkCmdBlitImage2KHR, NULL }, \
    { "vkext", "vkCmdResolveImage2KHR", t_vkCmdResolveImage2KHR, NULL }, \
    { "vkext", "vkGetDeviceFaultInfoEXT", t_vkGetDeviceFaultInfoEXT, NULL }, \
    { "vkext", "vkAcquireWinrtDisplayNV", t_vkAcquireWinrtDisplayNV, NULL }, \
    { "vkext", "vkGetWinrtDisplayNV", t_vkGetWinrtDisplayNV, NULL }, \
    { "vkext", "vkCmdSetVertexInputEXT", t_vkCmdSetVertexInputEXT, NULL }, \
    { "vkext", "vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI", t_vkGetDeviceSubpassShadingMaxWorkgroupSizeHUAWEI, NULL }, \
    { "vkext", "vkCmdSubpassShadingHUAWEI", t_vkCmdSubpassShadingHUAWEI, NULL }, \
    { "vkext", "vkCmdBindInvocationMaskHUAWEI", t_vkCmdBindInvocationMaskHUAWEI, NULL }, \
    { "vkext", "vkGetMemoryRemoteAddressNV", t_vkGetMemoryRemoteAddressNV, NULL }, \
    { "vkext", "vkGetPipelinePropertiesEXT", t_vkGetPipelinePropertiesEXT, NULL }, \
    { "vkext", "vkCmdSetPatchControlPointsEXT", t_vkCmdSetPatchControlPointsEXT, NULL }, \
    { "vkext", "vkCmdSetRasterizerDiscardEnableEXT", t_vkCmdSetRasterizerDiscardEnableEXT, NULL }, \
    { "vkext", "vkCmdSetDepthBiasEnableEXT", t_vkCmdSetDepthBiasEnableEXT, NULL }, \
    { "vkext", "vkCmdSetLogicOpEXT", t_vkCmdSetLogicOpEXT, NULL }, \
    { "vkext", "vkCmdSetPrimitiveRestartEnableEXT", t_vkCmdSetPrimitiveRestartEnableEXT, NULL }, \
    { "vkext", "vkCmdSetColorWriteEnableEXT", t_vkCmdSetColorWriteEnableEXT, NULL }, \
    { "vkext", "vkCmdTraceRaysIndirect2KHR", t_vkCmdTraceRaysIndirect2KHR, NULL }, \
    { "vkext", "vkCmdDrawMultiEXT", t_vkCmdDrawMultiEXT, NULL }, \
    { "vkext", "vkCmdDrawMultiIndexedEXT", t_vkCmdDrawMultiIndexedEXT, NULL }, \
    { "vkext", "vkCreateMicromapEXT", t_vkCreateMicromapEXT, NULL }, \
    { "vkext", "vkDestroyMicromapEXT", t_vkDestroyMicromapEXT, NULL }, \
    { "vkext", "vkCmdBuildMicromapsEXT", t_vkCmdBuildMicromapsEXT, NULL }, \
    { "vkext", "vkBuildMicromapsEXT", t_vkBuildMicromapsEXT, NULL }, \
    { "vkext", "vkCopyMicromapEXT", t_vkCopyMicromapEXT, NULL }, \
    { "vkext", "vkCopyMicromapToMemoryEXT", t_vkCopyMicromapToMemoryEXT, NULL }, \
    { "vkext", "vkCopyMemoryToMicromapEXT", t_vkCopyMemoryToMicromapEXT, NULL }, \
    { "vkext", "vkWriteMicromapsPropertiesEXT", t_vkWriteMicromapsPropertiesEXT, NULL }, \
    { "vkext", "vkCmdCopyMicromapEXT", t_vkCmdCopyMicromapEXT, NULL }, \
    { "vkext", "vkCmdCopyMicromapToMemoryEXT", t_vkCmdCopyMicromapToMemoryEXT, NULL }, \
    { "vkext", "vkCmdCopyMemoryToMicromapEXT", t_vkCmdCopyMemoryToMicromapEXT, NULL }, \
    { "vkext", "vkCmdWriteMicromapsPropertiesEXT", t_vkCmdWriteMicromapsPropertiesEXT, NULL }, \
    { "vkext", "vkGetDeviceMicromapCompatibilityEXT", t_vkGetDeviceMicromapCompatibilityEXT, NULL }, \
    { "vkext", "vkGetMicromapBuildSizesEXT", t_vkGetMicromapBuildSizesEXT, NULL }, \
    { "vkext", "vkCmdDrawClusterHUAWEI", t_vkCmdDrawClusterHUAWEI, NULL }, \
    { "vkext", "vkCmdDrawClusterIndirectHUAWEI", t_vkCmdDrawClusterIndirectHUAWEI, NULL }, \
    { "vkext", "vkSetDeviceMemoryPriorityEXT", t_vkSetDeviceMemoryPriorityEXT, NULL }, \
    { "vkext", "vkGetDeviceBufferMemoryRequirementsKHR", t_vkGetDeviceBufferMemoryRequirementsKHR, NULL }, \
    { "vkext", "vkGetDeviceImageMemoryRequirementsKHR", t_vkGetDeviceImageMemoryRequirementsKHR, NULL }, \
    { "vkext", "vkGetDeviceImageSparseMemoryRequirementsKHR", t_vkGetDeviceImageSparseMemoryRequirementsKHR, NULL }, \
    { "vkext", "vkGetDescriptorSetLayoutHostMappingInfoVALVE", t_vkGetDescriptorSetLayoutHostMappingInfoVALVE, NULL }, \
    { "vkext", "vkGetDescriptorSetHostMappingVALVE", t_vkGetDescriptorSetHostMappingVALVE, NULL }, \
    { "vkext", "vkCmdCopyMemoryIndirectNV", t_vkCmdCopyMemoryIndirectNV, NULL }, \
    { "vkext", "vkCmdCopyMemoryToImageIndirectNV", t_vkCmdCopyMemoryToImageIndirectNV, NULL }, \
    { "vkext", "vkCmdDecompressMemoryNV", t_vkCmdDecompressMemoryNV, NULL }, \
    { "vkext", "vkCmdDecompressMemoryIndirectCountNV", t_vkCmdDecompressMemoryIndirectCountNV, NULL }, \
    { "vkext", "vkGetPipelineIndirectMemoryRequirementsNV", t_vkGetPipelineIndirectMemoryRequirementsNV, NULL }, \
    { "vkext", "vkCmdUpdatePipelineIndirectBufferNV", t_vkCmdUpdatePipelineIndirectBufferNV, NULL }, \
    { "vkext", "vkGetPipelineIndirectDeviceAddressNV", t_vkGetPipelineIndirectDeviceAddressNV, NULL }, \
    { "vkext", "vkCmdSetTessellationDomainOriginEXT", t_vkCmdSetTessellationDomainOriginEXT, NULL }, \
    { "vkext", "vkCmdSetDepthClampEnableEXT", t_vkCmdSetDepthClampEnableEXT, NULL }, \
    { "vkext", "vkCmdSetPolygonModeEXT", t_vkCmdSetPolygonModeEXT, NULL }, \
    { "vkext", "vkCmdSetRasterizationSamplesEXT", t_vkCmdSetRasterizationSamplesEXT, NULL }, \
    { "vkext", "vkCmdSetSampleMaskEXT", t_vkCmdSetSampleMaskEXT, NULL }, \
    { "vkext", "vkCmdSetAlphaToCoverageEnableEXT", t_vkCmdSetAlphaToCoverageEnableEXT, NULL }, \
    { "vkext", "vkCmdSetAlphaToOneEnableEXT", t_vkCmdSetAlphaToOneEnableEXT, NULL }, \
    { "vkext", "vkCmdSetLogicOpEnableEXT", t_vkCmdSetLogicOpEnableEXT, NULL }, \
    { "vkext", "vkCmdSetColorBlendEnableEXT", t_vkCmdSetColorBlendEnableEXT, NULL }, \
    { "vkext", "vkCmdSetColorBlendEquationEXT", t_vkCmdSetColorBlendEquationEXT, NULL }, \
    { "vkext", "vkCmdSetColorWriteMaskEXT", t_vkCmdSetColorWriteMaskEXT, NULL }, \
    { "vkext", "vkCmdSetRasterizationStreamEXT", t_vkCmdSetRasterizationStreamEXT, NULL }, \
    { "vkext", "vkCmdSetConservativeRasterizationModeEXT", t_vkCmdSetConservativeRasterizationModeEXT, NULL }, \
    { "vkext", "vkCmdSetExtraPrimitiveOverestimationSizeEXT", t_vkCmdSetExtraPrimitiveOverestimationSizeEXT, NULL }, \
    { "vkext", "vkCmdSetDepthClipEnableEXT", t_vkCmdSetDepthClipEnableEXT, NULL }, \
    { "vkext", "vkCmdSetSampleLocationsEnableEXT", t_vkCmdSetSampleLocationsEnableEXT, NULL }, \
    { "vkext", "vkCmdSetColorBlendAdvancedEXT", t_vkCmdSetColorBlendAdvancedEXT, NULL }, \
    { "vkext", "vkCmdSetProvokingVertexModeEXT", t_vkCmdSetProvokingVertexModeEXT, NULL }, \
    { "vkext", "vkCmdSetLineRasterizationModeEXT", t_vkCmdSetLineRasterizationModeEXT, NULL }, \
    { "vkext", "vkCmdSetLineStippleEnableEXT", t_vkCmdSetLineStippleEnableEXT, NULL }, \
    { "vkext", "vkCmdSetDepthClipNegativeOneToOneEXT", t_vkCmdSetDepthClipNegativeOneToOneEXT, NULL }, \
    { "vkext", "vkCmdSetViewportWScalingEnableNV", t_vkCmdSetViewportWScalingEnableNV, NULL }, \
    { "vkext", "vkCmdSetViewportSwizzleNV", t_vkCmdSetViewportSwizzleNV, NULL }, \
    { "vkext", "vkCmdSetCoverageToColorEnableNV", t_vkCmdSetCoverageToColorEnableNV, NULL }, \
    { "vkext", "vkCmdSetCoverageToColorLocationNV", t_vkCmdSetCoverageToColorLocationNV, NULL }, \
    { "vkext", "vkCmdSetCoverageModulationModeNV", t_vkCmdSetCoverageModulationModeNV, NULL }, \
    { "vkext", "vkCmdSetCoverageModulationTableEnableNV", t_vkCmdSetCoverageModulationTableEnableNV, NULL }, \
    { "vkext", "vkCmdSetCoverageModulationTableNV", t_vkCmdSetCoverageModulationTableNV, NULL }, \
    { "vkext", "vkCmdSetShadingRateImageEnableNV", t_vkCmdSetShadingRateImageEnableNV, NULL }, \
    { "vkext", "vkCmdSetRepresentativeFragmentTestEnableNV", t_vkCmdSetRepresentativeFragmentTestEnableNV, NULL }, \
    { "vkext", "vkCmdSetCoverageReductionModeNV", t_vkCmdSetCoverageReductionModeNV, NULL }, \
    { "vkext", "vkGetShaderModuleIdentifierEXT", t_vkGetShaderModuleIdentifierEXT, NULL }, \
    { "vkext", "vkGetShaderModuleCreateInfoIdentifierEXT", t_vkGetShaderModuleCreateInfoIdentifierEXT, NULL }, \
    { "vkext", "vkGetPhysicalDeviceOpticalFlowImageFormatsNV", t_vkGetPhysicalDeviceOpticalFlowImageFormatsNV, NULL }, \
    { "vkext", "vkCreateOpticalFlowSessionNV", t_vkCreateOpticalFlowSessionNV, NULL }, \
    { "vkext", "vkDestroyOpticalFlowSessionNV", t_vkDestroyOpticalFlowSessionNV, NULL }, \
    { "vkext", "vkBindOpticalFlowSessionImageNV", t_vkBindOpticalFlowSessionImageNV, NULL }, \
    { "vkext", "vkCmdOpticalFlowExecuteNV", t_vkCmdOpticalFlowExecuteNV, NULL }, \
    { "vkext", "vkCmdBindIndexBuffer2KHR", t_vkCmdBindIndexBuffer2KHR, NULL }, \
    { "vkext", "vkGetRenderingAreaGranularityKHR", t_vkGetRenderingAreaGranularityKHR, NULL }, \
    { "vkext", "vkGetDeviceImageSubresourceLayoutKHR", t_vkGetDeviceImageSubresourceLayoutKHR, NULL }, \
    { "vkext", "vkGetImageSubresourceLayout2KHR", t_vkGetImageSubresourceLayout2KHR, NULL }, \
    { "vkext", "vkCreateShadersEXT", t_vkCreateShadersEXT, NULL }, \
    { "vkext", "vkDestroyShaderEXT", t_vkDestroyShaderEXT, NULL }, \
    { "vkext", "vkGetShaderBinaryDataEXT", t_vkGetShaderBinaryDataEXT, NULL }, \
    { "vkext", "vkCmdBindShadersEXT", t_vkCmdBindShadersEXT, NULL }, \
    { "vkext", "vkGetFramebufferTilePropertiesQCOM", t_vkGetFramebufferTilePropertiesQCOM, NULL }, \
    { "vkext", "vkGetDynamicRenderingTilePropertiesQCOM", t_vkGetDynamicRenderingTilePropertiesQCOM, NULL }, \
    { "vkext", "vkQueueNotifyOutOfBandNV", t_vkQueueNotifyOutOfBandNV, NULL }, \
    { "vkext", "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR", t_vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR, NULL }, \
    { "vkext", "vkCmdSetAttachmentFeedbackLoopEnableEXT", t_vkCmdSetAttachmentFeedbackLoopEnableEXT, NULL }, \
    { "vkext", "vkGetPhysicalDeviceCalibrateableTimeDomainsKHR", t_vkGetPhysicalDeviceCalibrateableTimeDomainsKHR, NULL }, \
    { "vkext", "vkGetCalibratedTimestampsKHR", t_vkGetCalibratedTimestampsKHR, NULL }, \
    { "vkext", "vkCmdBindDescriptorSets2KHR", t_vkCmdBindDescriptorSets2KHR, NULL }, \
    { "vkext", "vkCmdPushConstants2KHR", t_vkCmdPushConstants2KHR, NULL }, \
    { "vkext", "vkCmdPushDescriptorSet2KHR", t_vkCmdPushDescriptorSet2KHR, NULL }, \
    { "vkext", "vkCmdPushDescriptorSetWithTemplate2KHR", t_vkCmdPushDescriptorSetWithTemplate2KHR, NULL }, \
    { "vkext", "vkCmdSetDescriptorBufferOffsets2EXT", t_vkCmdSetDescriptorBufferOffsets2EXT, NULL }, \
    { "vkext", "vkCmdBindDescriptorBufferEmbeddedSamplers2EXT", t_vkCmdBindDescriptorBufferEmbeddedSamplers2EXT, NULL }, \
    { "vulkan-1", "vkMapMemory2", h_vkMapMemory2, NULL }, \
    { "vulkan-1", "vkUnmapMemory2", t_vkUnmapMemory2, NULL }, \
    { "vulkan-1", "vkCmdBindIndexBuffer2", t_vkCmdBindIndexBuffer2, NULL }, \
    { "vulkan-1", "vkGetRenderingAreaGranularity", t_vkGetRenderingAreaGranularity, NULL }, \
    { "vulkan-1", "vkGetDeviceImageSubresourceLayout", t_vkGetDeviceImageSubresourceLayout, NULL }, \
    { "vulkan-1", "vkGetImageSubresourceLayout2", t_vkGetImageSubresourceLayout2, NULL }, \
    { "vulkan-1", "vkCmdPushDescriptorSet", t_vkCmdPushDescriptorSet, NULL }, \
    { "vulkan-1", "vkCmdPushDescriptorSetWithTemplate", t_vkCmdPushDescriptorSetWithTemplate, NULL }, \
    { "vulkan-1", "vkCmdBindDescriptorSets2", t_vkCmdBindDescriptorSets2, NULL }, \
    { "vulkan-1", "vkCmdPushConstants2", t_vkCmdPushConstants2, NULL }, \
    { "vulkan-1", "vkCmdPushDescriptorSet2", t_vkCmdPushDescriptorSet2, NULL }, \
    { "vulkan-1", "vkCmdPushDescriptorSetWithTemplate2", t_vkCmdPushDescriptorSetWithTemplate2, NULL }, \
    { "vulkan-1", "vkCopyMemoryToImage", t_vkCopyMemoryToImage, NULL }, \
    { "vulkan-1", "vkCopyImageToMemory", t_vkCopyImageToMemory, NULL }, \
    { "vulkan-1", "vkCopyImageToImage", t_vkCopyImageToImage, NULL }, \
    { "vulkan-1", "vkTransitionImageLayout", t_vkTransitionImageLayout, NULL }, \
    { "vulkan-1", "vkCmdSetLineStipple", t_vkCmdSetLineStipple, NULL }, \
    { "vulkan-1", "vkCmdSetLineStippleKHR", t_vkCmdSetLineStippleKHR, NULL }, \

