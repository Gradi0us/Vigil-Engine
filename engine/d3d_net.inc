// Tài nguyên theo swapchain. Chỉ thay view nguồn khi fence của khung đã báo.
#include "d3d_net_spv.h"
typedef struct { float gain; int linear, srgb, optics; } NetSettings;
_Static_assert(sizeof(NetSettings) == 16, "NetSettings");

static void net_drop(Dev *d, Net *n) {
    if (n->pipe) d->vkDestroyPipeline(d->h, n->pipe, NULL);
    if (n->pool) d->vkDestroyDescriptorPool(d->h, n->pool, NULL);
    if (n->layout) d->vkDestroyPipelineLayout(d->h, n->layout, NULL);
    if (n->bindings) d->vkDestroyDescriptorSetLayout(d->h, n->bindings, NULL);
    if (n->sampler) d->vkDestroySampler(d->h, n->sampler, NULL);
    for (int i = 0; i < FRAMES; i++) if (n->src[i]) d->vkDestroyImageView(d->h, n->src[i], NULL);
    for (int i = 0; i < IMAGES; i++) if (n->dst[i]) d->vkDestroyImageView(d->h, n->dst[i], NULL);
    *n = (Net){0};
}

static bool net_make(Swap *s) {
    Dev *d = s->d;
    Net *n = &s->net;
    VkSamplerCreateInfo sm = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE };
    if (d->vkCreateSampler(d->h, &sm, NULL, &n->sampler)) { n->sampler = 0; return false; }
    VkDescriptorSetLayoutBinding binding = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo dl = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &binding };
    if (d->vkCreateDescriptorSetLayout(d->h, &dl, NULL, &n->bindings)) { n->bindings = 0; return false; }
    VkPushConstantRange range = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(NetSettings) };
    VkPipelineLayoutCreateInfo pl = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &n->bindings, .pushConstantRangeCount = 1, .pPushConstantRanges = &range };
    if (d->vkCreatePipelineLayout(d->h, &pl, NULL, &n->layout)) { n->layout = 0; return false; }
    VkDescriptorPoolSize size = { binding.descriptorType, FRAMES };
    VkDescriptorPoolCreateInfo pool = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = FRAMES, .poolSizeCount = 1, .pPoolSizes = &size };
    if (d->vkCreateDescriptorPool(d->h, &pool, NULL, &n->pool)) { n->pool = 0; return false; }
    VkDescriptorSetLayout sets[FRAMES];
    for (int i = 0; i < FRAMES; i++) sets[i] = n->bindings;
    VkDescriptorSetAllocateInfo alloc = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = n->pool, .descriptorSetCount = FRAMES, .pSetLayouts = sets };
    if (d->vkAllocateDescriptorSets(d->h, &alloc, n->set)) return false;

    VkPipelineShaderStageCreateInfo stages[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .pName = "main" }
    };
    VkPipelineVertexInputStateCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    const VkDynamicState states[] = { VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT };
    VkPipelineDynamicStateCreateInfo dynamic = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = states };
    VkPipelineViewportStateCreateInfo view = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1 };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineColorBlendAttachmentState color = { .colorWriteMask = 15 };
    VkPipelineColorBlendStateCreateInfo blend = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &color };
    VkPipelineRenderingCreateInfo render = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1, .pColorAttachmentFormats = &s->cfmt };
    VkGraphicsPipelineCreateInfo pipe = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &render,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
        .pDynamicState = &dynamic, .pViewportState = &view, .pRasterizationState = &raster, .pMultisampleState = &ms, .pColorBlendState = &blend, .layout = n->layout };
    VkShaderModuleCreateInfo code = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof(net_vert), .pCode = net_vert };
    if (d->vkCreateShaderModule(d->h, &code, NULL, &stages[0].module)) return false;
    code.codeSize = sizeof(net_frag); code.pCode = net_frag;
    VkResult r = d->vkCreateShaderModule(d->h, &code, NULL, &stages[1].module);
    if (!r) {
        r = d->vkCreateGraphicsPipelines(d->h, VK_NULL_HANDLE, 1, &pipe, NULL, &n->pipe);
        d->vkDestroyShaderModule(d->h, stages[1].module, NULL);
    }
    d->vkDestroyShaderModule(d->h, stages[0].module, NULL);
    return !r;
}

static bool net_rgba(VkFormat f) {
    return f == VF(R8G8B8A8_UNORM) || f == VF(B8G8R8A8_UNORM) || f == VF(R8G8B8A8_SRGB) || f == VF(B8G8R8A8_SRGB);
}

static bool net_prepare(Swap *s, VkImage src, VkFormat fmt, bool sampled, u32 samples, int optics) {
    Dev *d = s->d;
    Net *n = &s->net;
    if (!sampled || samples > 1 || !s->drawable || n->failed || !net_rgba(s->cfmt) || (!net_rgba(fmt) && fmt != VF(R16G16B16A16_SFLOAT))) return false;
    if (fmt == VF(R16G16B16A16_SFLOAT) && (optics || atomic_load_explicit(&s->scrgb, memory_order_relaxed))) return false;
    if (n->checked != fmt) {
        if (!fmt_can(d, fmt, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ||
            !fmt_can(d, s->cfmt, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) return false;
        n->checked = fmt;
    }
    if (!n->pipe && !net_make(s)) { net_drop(d, n); n->failed = true; return false; }
    u32 k = s->head % FRAMES;
    VkImageViewCreateInfo view = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = s->cfmt, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView v;
    for (u32 at = 0; at < s->img_n; at++) if (!n->dst[at]) {
        view.image = s->img[at];
        if (d->vkCreateImageView(d->h, &view, NULL, &v)) return false;
        n->dst[at] = v;
    }
    VkImageViewUsageCreateInfo usage = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, .usage = VK_IMAGE_USAGE_SAMPLED_BIT };
    view.image = src; view.format = fmt; view.pNext = &usage;
    if (d->vkCreateImageView(d->h, &view, NULL, &v)) return false;
    if (n->src[k]) d->vkDestroyImageView(d->h, n->src[k], NULL);
    n->src[k] = v;
    VkDescriptorImageInfo info = { n->sampler, v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = n->set[k],
        .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &info };
    d->vkUpdateDescriptorSets(d->h, 1, &write, 0, NULL);

    return true;
}

static void net_draw(Swap *s, Frame *f, u32 at, VkImage src, VkImageLayout layout, bool linear, int level, int optics, Picture area, bool intermediate) {
    Dev *d = s->d;
    Net *n = &s->net;
    u32 k = s->head % FRAMES;
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkCommandBuffer cmd = f->cmd;
    const VkPipelineStageFlags2 all = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, out = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkImageMemoryBarrier2 a[2] = {
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = all, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
          .oldLayout = layout, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .image = src, .subresourceRange = range,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED },
        { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = out, .dstStageMask = out, .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
          .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .image = s->img[at], .subresourceRange = range,
          .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED }
    };
    if (intermediate) {
        a[1].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        a[1].srcStageMask = all;
        a[1].srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    }
    barriers(d, cmd, a, 2, NULL);
    VkRenderingAttachmentInfo target = { .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = n->dst[at],
        .imageLayout = a[1].newLayout, .clearValue.color.float32 = { 0, 0, 0, 1 },
        .loadOp = area.w == area.width && area.h == area.height ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
    VkRenderingInfo render = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea.extent = { s->cw, s->ch },
        .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &target };
    // Ghi thẳng sang UNORM kể cả khi đường blit cần mid.
    NetSettings pc = { !level ? 0.f : level == 1 ? 0.45f : level == 2 ? 0.85f : 1.4f, linear, s->cfmt == VF(R8G8B8A8_SRGB) || s->cfmt == VF(B8G8R8A8_SRGB), optics };
    d->vkCmdBeginRendering(cmd, &render);
    d->vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, n->pipe);
    d->vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, n->layout, 0, 1, &n->set[k], 0, NULL);
    d->vkCmdPushConstants(cmd, n->layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
    VkViewport vp = { area.x, area.y, area.w, area.h, 0, 1 };
    VkRect2D rect = { { area.x, area.y }, { area.w, area.h } };
    d->vkCmdSetViewportWithCount(cmd, 1, &vp);
    d->vkCmdSetScissorWithCount(cmd, 1, &rect);
    d->vkCmdDraw(cmd, 3, 1, 0, 0);
    d->vkCmdEndRendering(cmd);
    for (int i = 0; i < 2; i++) {
        a[i].oldLayout = a[i].newLayout;
        a[i].newLayout = i && !intermediate ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : layout;
        a[i].srcStageMask = a[i].dstStageMask; a[i].srcAccessMask = a[i].dstAccessMask;
        a[i].dstStageMask = all; a[i].dstAccessMask = i && !intermediate ? 0 : VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    }
    if (!intermediate && s->fm) {
        a[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        a[1].dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        a[1].dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    }
    barriers(d, cmd, a, 2, NULL);
}
