// Check actual upload helper calls with the recorder replaced by a synchronous sink.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vulkan/vulkan.h>

static unsigned seen, calls, limit;
static VkBufferImageCopy make_copy(unsigned i) {
    return (VkBufferImageCopy){
        .bufferOffset = 0x100000080ull + 4096ull * i,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i / 6, i % 6, 1},
        .imageExtent = {32u >> (i / 6 % 6), 31u - i / 6 % 6, 1}
    };
}
static void sink(VkCommandBuffer cb, VkBuffer buf, VkImage img, VkImageLayout layout,
                 uint32_t n, const VkBufferImageCopy *r) {
    assert(cb == (VkCommandBuffer)(uintptr_t)1 && buf == (VkBuffer)(uintptr_t)2 && img == (VkImage)(uintptr_t)3);
    assert(layout == VK_IMAGE_LAYOUT_GENERAL && n && n <= limit);
    calls++;
    for (unsigned i = 0; i < n; i++) {
        VkBufferImageCopy ref = make_copy(seen++);
        assert(r[i].bufferOffset == ref.bufferOffset && !r[i].bufferRowLength && !r[i].bufferImageHeight);
        assert(r[i].imageSubresource.aspectMask == ref.imageSubresource.aspectMask);
        assert(r[i].imageSubresource.mipLevel == ref.imageSubresource.mipLevel);
        assert(r[i].imageSubresource.baseArrayLayer == ref.imageSubresource.baseArrayLayer);
        assert(r[i].imageSubresource.layerCount == 1);
        assert(!r[i].imageOffset.x && !r[i].imageOffset.y && !r[i].imageOffset.z);
        assert(r[i].imageExtent.width == ref.imageExtent.width && r[i].imageExtent.height == ref.imageExtent.height);
        assert(r[i].imageExtent.depth == 1);
    }
}
#define vkCmdCopyBufferToImage sink
#include "../upload_regions.h"

int main(void) {
    VkCommandBuffer cb = (VkCommandBuffer)(uintptr_t)1;
    VkBuffer buf = (VkBuffer)(uintptr_t)2;
    VkImage img = (VkImage)(uintptr_t)3;
    up_regions q;
    for (int batch = 0; batch <= 1; batch++) for (unsigned count = 0; count <= 65; count++) {
        up_regions_begin(&q, batch);
        seen = calls = 0;
        limit = batch ? UP_REGION_CAP : 1;
        for (unsigned i = 0; i < count; i++) {
            VkBufferImageCopy r = make_copy(i);
            up_regions_add(&q, cb, buf, img, &r);
            assert(seen == i + 1 - ((i + 1) % limit));
        }
        up_regions_flush(&q, cb, buf, img);
        up_regions_flush(&q, cb, buf, img);
        assert(seen == count && !q.used && calls == q.calls && calls == (count + limit - 1) / limit);
    }
    uint8_t src[4096], out[4096], ref[4096];
    for (unsigned i = 0; i < sizeof src; i++) src[i] = (uint8_t)(i * 139u + i / 7);
    for (unsigned stride = 1; stride <= 128; stride++) for (unsigned pitch = 1; pitch <= stride; pitch++) {
        memset(out, 0xcd, sizeof out);
        memset(ref, 0xcd, sizeof ref);
        for (size_t y = 0; y < 31; y++) memcpy(ref + 1 + y * pitch, src + 3 + y * stride, pitch);
        up_copy_rows(out + 1, src + 3, 31, pitch, stride);
        assert(!memcmp(out, ref, sizeof ref));
    }
    puts("PASS: 132 upload sequences, 8256 contiguous and padded row copies");
    return 0;
}
