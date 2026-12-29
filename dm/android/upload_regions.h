// A batch uses a single staging slice and a single destination image.
// Each record describes a distinct (mip, layer), in the same order as the
// bytes in staging. Flush before the barrier or before leaving this upload.
// Include after gfx_vk_rec.inc so the normal recorder owns the payload.
#pragma once
#include <stdint.h>
#include <string.h>

enum { UP_REGION_CAP = 16 };
typedef struct {
    VkBufferImageCopy region[UP_REGION_CAP];
    uint32_t used, limit, calls;
} up_regions;

static inline void up_regions_begin(up_regions *q, int batch) {
    q->used = q->calls = 0;
    q->limit = batch ? UP_REGION_CAP : 1;
}
static inline void up_regions_flush(up_regions *q, VkCommandBuffer cb, VkBuffer buf, VkImage img) {
    if (!q->used) return;
    vkCmdCopyBufferToImage(cb, buf, img, VK_IMAGE_LAYOUT_GENERAL, q->used, q->region);
    q->used = 0;
    q->calls++;
}
static inline void up_regions_add(up_regions *q, VkCommandBuffer cb, VkBuffer buf, VkImage img,
                                  const VkBufferImageCopy *region) {
    q->region[q->used++] = *region;
    if (q->used == q->limit) up_regions_flush(q, cb, buf, img);
}

// A packed mip across contiguous 2D layers. Zero strides use the extent,
// including the rounded final block row of a compressed image.
static inline VkBufferImageCopy up_layer_region(VkDeviceSize offset, uint32_t mip,
                                              uint32_t first, uint32_t count,
                                              uint32_t width, uint32_t height) {
    return (VkBufferImageCopy){.bufferOffset = offset,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, first, count},
        .imageExtent = {width, height, 1}};
}

// Caller checks stride >= pitch. Do not read padding of the last row.
static inline void up_copy_rows(uint8_t *dst, const uint8_t *src, size_t rows, size_t pitch, size_t stride) {
    if (stride == pitch) memcpy(dst, src, rows * pitch);
    else for (size_t r = 0; r < rows; r++) memcpy(dst + r * pitch, src + r * stride, pitch);
}
