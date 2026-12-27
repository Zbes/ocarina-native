// Exercise the production packing and consumer against a fake Vulkan driver.
// cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_rec_batch.c -o /tmp/t_rec_batch
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../rec_desc.h"

enum { UPDATE = 4, BIND, SUBMIT, WRAP, RING = 2 * RD_BYTES_MAX };
_Alignas(16) static uint8_t ring[RING];
static uint32_t calls, seen;
static void record(VkDevice dev, uint32_t count, const VkWriteDescriptorSet *w,
                   uint32_t copies, const VkCopyDescriptorSet *c) {
    assert(!dev && !copies && !c && count && count <= RD_MAX);
    ++calls;
    for (uint32_t i = 0; i < count; ++i, ++seen) {
        assert(w[i].sType == VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET && !w[i].pNext);
        assert(w[i].dstSet == (VkDescriptorSet)(uintptr_t)(1 + seen / 3));
        assert(w[i].dstBinding == seen % 3);
        assert(w[i].descriptorCount == 1);
        const void *p = rd_src(w + i);
        assert((uintptr_t)p >= (uintptr_t)ring && (uintptr_t)p < (uintptr_t)(ring + RING));
        if (seen % 3 == 0) assert(w[i].pBufferInfo->offset == 64 * seen);
        if (seen % 3 == 1) assert(w[i].pImageInfo->imageView == (VkImageView)(uintptr_t)(seen + 1));
        if (seen % 3 == 2) assert(*w[i].pTexelBufferView == (VkBufferView)(uintptr_t)(seen + 2));
    }
}
#define vkUpdateDescriptorSets record
#include "../rec_batch.h"

static uint32_t put(uint32_t at, uint32_t index, uint32_t count) {
    VkWriteDescriptorSet w[RD_MAX];
    VkDescriptorBufferInfo b[RD_MAX];
    VkDescriptorImageInfo im[RD_MAX];
    VkBufferView v[RD_MAX];
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t id = index + i;
        w[i] = (VkWriteDescriptorSet){.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
              .dstSet = (VkDescriptorSet)(uintptr_t)(1 + id / 3), .dstBinding = id % 3, .descriptorCount = 1};
        switch (id % 3) {
            case 0:
                b[i] = (VkDescriptorBufferInfo){.offset = 64 * id, .range = 64};
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                w[i].pBufferInfo = &b[i]; break;
            case 1:
                im[i] = (VkDescriptorImageInfo){.imageView = (VkImageView)(uintptr_t)(id + 1)};
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                w[i].pImageInfo = &im[i]; break;
            default:
                v[i] = (VkBufferView)(uintptr_t)(id + 2);
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
                w[i].pTexelBufferView = &v[i];
        }
    }
    size_t size = rd_size(count, w);
    assert(size);
    rq_hdr *h = (void *)(ring + at);
    a_updds *a = (void *)(h + 1);
    uint32_t n = (uint32_t)((sizeof *h + sizeof *a + size + 15) & ~(size_t)15);
    assert(at + n <= RING);
    *h = (rq_hdr){UPDATE, n, VK_NULL_HANDLE};
    *a = (a_updds){count, 0};
    rd_pack((uint8_t *)(a + 1), count, w);
    return at + n;
}
static void check(uint32_t published, uint32_t contiguous, int enabled,
                  uint32_t expect_bytes, uint32_t expect_count, uint32_t expect_saved) {
    uint32_t saved = UINT32_MAX;
    calls = seen = 0;
    uint32_t bytes = rq_desc_updates(VK_NULL_HANDLE, ring, published, contiguous, enabled, &saved);
    assert(bytes == expect_bytes && calls == 1 && seen == expect_count && saved == expect_saved);
}
int main(void) {
    uint32_t a = put(0, 0, 5), b = put(a, 5, 7), c = put(b, 12, 9);
    check(c, RING, 1, c, 21, 2);
    check(c, RING, 0, a, 5, 0);
    check(a, RING, 1, a, 5, 0);
    check(b, RING, 1, b, 12, 1);
    check(c, a, 1, a, 5, 0);   // exact physical end without a wrap marker
    check(c, b, 1, b, 12, 1);
    check(b - 1, RING, 1, a, 5, 0);
    for (uint32_t op = BIND; op <= WRAP; ++op) {
        *(rq_hdr *)(void *)(ring + a) = (rq_hdr){op, sizeof(rq_hdr), VK_NULL_HANDLE};
        check(c, RING, 1, a, 5, 0);
    }
    for (uint32_t n = 1; n <= RD_MAX; ++n) {
        a = put(0, 0, n);
        b = put(a, n, RD_MAX + 1 - n);
        check(b, RING, 1, a, n, 0);   // cannot split an individual record
        if (n == RD_MAX) continue;
        b = put(a, n, RD_MAX - n);
        c = put(b, RD_MAX, 1);
        check(c, RING, 1, b, RD_MAX, 1);
    }
    a = put(0, 0, 1);
    put(a, 1, 1);
    ((rq_hdr *)(void *)(ring + a))->n = RD_BYTES_MAX;
    check(a + RD_BYTES_MAX, RING, 1, a, 1, 0);
    puts("PASS: adjacent descriptor writes, packing order, ring bounds, publication and limits");
    return 0;
}
