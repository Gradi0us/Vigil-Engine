static bool rt_views(Dev *device, VkImageCreateInfo *image, FmtList *fl, bool typed) {
    const VkImageCreateInfo i = *image;
    VkFormat vf = i.format;
    if ((i.flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) &&
        vram_views(i.usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, typed,
                   i.usage & VK_IMAGE_USAGE_STORAGE_BIT, i.flags & VK_IMAGE_CREATE_ALIAS_BIT)) {
        // Giữ cả view sRGB cho đích màu đã định kiểu.
        VkFormat pair = VK_FORMAT_UNDEFINED;
        switch (vf) {
        case VK_FORMAT_R8G8B8A8_UNORM: pair = VK_FORMAT_R8G8B8A8_SRGB; break;
        case VK_FORMAT_R8G8B8A8_SRGB: pair = VK_FORMAT_R8G8B8A8_UNORM; break;
        case VK_FORMAT_B8G8R8A8_UNORM: pair = VK_FORMAT_B8G8R8A8_SRGB; break;
        case VK_FORMAT_B8G8R8A8_SRGB: pair = VK_FORMAT_B8G8R8A8_UNORM; break;
        default: break;
        }
        if (pair && device->vkGetPhysicalDeviceImageFormatProperties2) {
            VkFormat views[] = { vf, pair };
            VkImageFormatListCreateInfo list = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, NULL, 2, views };
            VkPhysicalDeviceImageFormatInfo2 query = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
                &list, vf, i.imageType, i.tiling, i.usage, i.flags };
            VkImageFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 };
            VkImageFormatProperties *a = &p.imageFormatProperties;
            if (!device->vkGetPhysicalDeviceImageFormatProperties2(device->phys, &query, &p) &&
                (a->sampleCounts & i.samples) && i.arrayLayers <= a->maxArrayLayers &&
                i.mipLevels <= a->maxMipLevels && i.extent.width <= a->maxExtent.width &&
                i.extent.height <= a->maxExtent.height && i.extent.depth <= a->maxExtent.depth) {
                fl->f[0] = vf;
                fl->f[1] = pair;
                fl->i = list;
                fl->i.pViewFormats = fl->f;
                image->pNext = &fl->i;
                fl->limited = true;
                return true;
            }
        }
    }
    return false;
}
