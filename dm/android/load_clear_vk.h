#pragma once
#include <vulkan/vulkan.h>

// Pass kind 0 is LOAD. Kinds 1..8 address colour slots 0..7 (including
// holes in the subpass). Depth and stencil have independent load operations.
enum { LC_DEPTH = 9, LC_STENCIL, LC_BOTH };

static inline unsigned load_clear_ds_kind(VkImageAspectFlags aspects) {
    switch (aspects) {
    case VK_IMAGE_ASPECT_DEPTH_BIT: return LC_DEPTH;
    case VK_IMAGE_ASPECT_STENCIL_BIT: return LC_STENCIL;
    case VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT: return LC_BOTH;
    default: return 0;
    }
}

static inline void load_clear_ds_ops(VkAttachmentDescription *at, unsigned kind) {
    if (kind == LC_DEPTH || kind == LC_BOTH) at->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    if (kind == LC_STENCIL || kind == LC_BOTH) at->stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
}

// The clear value array is indexed by attachment number, not output slot.
static inline unsigned load_clear_index(const VkFormat *formats, unsigned preceding) {
    unsigned n = 0;
    for (unsigned i = 0; i < preceding; ++i) n += formats[i] != VK_FORMAT_UNDEFINED;
    return n;
}
