// Helpers for choosing the same free ranges with less replay work.
// No handles or query results are retained across requests.
#pragma once
#include <vulkan/vulkan.h>
#include "img_heap.h"
#include "img_spare.h"

// Vulkan 1.1 returns the regular requirements alongside the dedicated flags.
// -1 requests the original fallback. Never treat missing data as permission
// to use the heap. The caller rechecks the flags on the legacy path.
static inline int ih_query2(PFN_vkGetImageMemoryRequirements2 query, VkDevice dev, VkImage img,
                            VkMemoryRequirements *out) {
    if (!query) return -1;
    VkMemoryDedicatedRequirements dr = {.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 r2 = {.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, .pNext = &dr};
    VkImageMemoryRequirementsInfo2 ri = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image = img};
    query(dev, &ri, &r2);
    if (out) {
        if (!r2.memoryRequirements.size || !r2.memoryRequirements.alignment || !r2.memoryRequirements.memoryTypeBits)
            return -1;
        *out = r2.memoryRequirements;
    }
    return dr.requiresDedicatedAllocation || dr.prefersDedicatedAllocation;
}

// Same ordering as ih_best, including the first range on ties. Vulkan
// alignments are powers of two, but retain the general implementation too.
static inline int ih_reuse_best(const ih_list *l, uint64_t bytes, uint64_t align, uint64_t *left) {
    if (!align || (align & (align - 1))) return ih_best(l, bytes, align, left);
    int best = -1;
    uint64_t slack = 0;
    for (uint32_t i = 0; i < l->n; ++i) {
        const ih_range r = l->r[i];
        if (r.size < bytes) continue;
        const uint64_t rest = r.size - bytes;
        if (best >= 0 && rest >= slack) continue;
        const uint64_t pad = (0ull - r.off) & (align - 1);
        if (pad > rest) continue;
        best = (int)i;
        slack = rest;
        if (!slack) break;
    }
    *left = slack;
    return best;
}

// No minimum-size changes or new memory types. Keep the earlier entry on ties.
static inline int ih_spare_better(uint64_t size, uint32_t type, uint64_t need, uint32_t bits, uint64_t best) {
    return (!best || size < best) && spare_fits(size, type, need, bits);
}
