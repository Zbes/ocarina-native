#pragma once
#include <vulkan/vulkan.h>

// Only the fixed fields of a single-buffer write are reusable. The caller
// fills *info (including offset/range) afresh before every call. No image or
// texel array pointers, descriptor sets, or dynamic offsets are cached here.
static inline unsigned stage_buffer_header(VkWriteDescriptorSet *w, const VkDescriptorBufferInfo *info,
                                           uint32_t binding, VkDescriptorType type, int keep) {
    if (keep && w->descriptorType == type && w->dstBinding == binding &&
        w->descriptorCount == 1 && w->pBufferInfo == info) {
        w->dstSet = VK_NULL_HANDLE;
        return 1;
    }
    *w = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, VK_NULL_HANDLE,
                                binding, 0, 1, type, NULL, info, NULL};
    return 0;
}
