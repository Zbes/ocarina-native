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

// In the lab's combined pass, bits 0..7 refer to the original slots, not
// their indices in the packed VkClearValue list. Bits 8 and 9 are independent
// because clearing depth must leave stencil intact and vice versa.
enum { LC_Z_BIT = 1u << 8, LC_S_BIT = 1u << 9, LC_DS_BITS = LC_Z_BIT | LC_S_BIT };
static inline unsigned load_clear_mask(unsigned kind) {
    if (kind >= 1 && kind <= 8) return 1u << (kind - 1);
    if (kind == LC_BOTH) return LC_DS_BITS;
    return kind == LC_DEPTH ? LC_Z_BIT : kind == LC_STENCIL ? LC_S_BIT : 0u;
}

static inline int load_clear_can_add(unsigned mask, unsigned kind) {
    const unsigned bits = load_clear_mask(kind);
    // The depth and stencil values occupy the same entry. Do not absorb
    // a second access to a slot, even if it clears the other aspect.
    return bits && !(mask & ((bits & LC_DS_BITS) ? LC_DS_BITS : bits));
}

static inline void load_clear_apply_mask(VkAttachmentDescription *at, unsigned mask, unsigned slot) {
    if (slot < 8) {
        if (mask & (1u << slot)) at->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    } else {
        if (mask & LC_Z_BIT) at->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        if (mask & LC_S_BIT) at->stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    }
}

// The clear value array is indexed by attachment number, not output slot.
static inline unsigned load_clear_index(const VkFormat *formats, unsigned preceding) {
    unsigned n = 0;
    for (unsigned i = 0; i < preceding; ++i) n += formats[i] != VK_FORMAT_UNDEFINED;
    return n;
}
