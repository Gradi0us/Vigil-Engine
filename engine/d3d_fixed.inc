// OPTIONS3 báo không hỗ trợ đổi giữa hai format đã định kiểu.
// Giữ các ngoại lệ có view sRGB, UAV, depth, ảnh alias và BC.
static const char *fixed_format(Dev *v, VkImageCreateInfo *i, const DxFmt *f, u32 dxgi) {
    if (bc_is(i->format)) return "BC";
    if (i->flags & VK_IMAGE_CREATE_ALIAS_BIT) return "alias";
    if (i->usage & VK_IMAGE_USAGE_STORAGE_BIT) return "UAV";
    if (f->depth) return "depth";
    if (dxgi == f->typeless) return "typeless";
    const DxFmt *base = f->typeless ? dx_format(f->typeless) : NULL;
    if (f->srgb || (base && base->srgb)) return "sRGB";
    if (!v->vkGetPhysicalDeviceImageFormatProperties2) return "thiếu truy vấn";
    VkImageCreateFlags flags = i->flags & ~(VkImageCreateFlags)
        (VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT);
    VkPhysicalDeviceImageFormatInfo2 q = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, .format = i->format,
        .type = i->imageType, .tiling = i->tiling, .usage = i->usage, .flags = flags
    };
    VkImageFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 };
    const VkImageFormatProperties *a = &p.imageFormatProperties;
    if (v->vkGetPhysicalDeviceImageFormatProperties2(v->phys, &q, &p) != VK_SUCCESS ||
        !(a->sampleCounts & i->samples) || i->mipLevels > a->maxMipLevels ||
        i->arrayLayers > a->maxArrayLayers || i->extent.width > a->maxExtent.width ||
        i->extent.height > a->maxExtent.height || i->extent.depth > a->maxExtent.depth)
        return "giới hạn GPU";
    i->flags = flags;
    i->pNext = NULL;
    return NULL;
}
