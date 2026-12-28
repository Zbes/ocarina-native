// Single-producer descriptor updates, in the existing R_UPDDS byte format.
// The consumer owns [retired, cursor). A failed attempt can touch only unpublished
// scratch at cursor. It never changes either cursor, signals or waits.
#pragma once
#include "rec_batch.h"
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

// Most buffer and image bindings write one 24-byte descriptor. Its metadata
// already occupies consecutive bytes in VkWriteDescriptorSet. Keep these
// checks with the copy so a Vulkan ABI change cannot silently reorder fields.
#define RQ_FIELD(src, dst) _Static_assert(offsetof(VkWriteDescriptorSet, src) - offsetof(VkWriteDescriptorSet, dstSet) == offsetof(rd_write, dst), "rd_write layout")
RQ_FIELD(dstSet, set);
RQ_FIELD(dstBinding, binding);
RQ_FIELD(dstArrayElement, elem);
RQ_FIELD(descriptorCount, count);
RQ_FIELD(descriptorType, type);
#undef RQ_FIELD
_Static_assert(sizeof(rd_write) == 24 && sizeof(VkDescriptorType) == 4, "packed descriptor header");
_Static_assert(RD_MAX * sizeof(rd_write) < RD_BYTES_MAX, "headers fit in descriptor block");

static inline void rq_pack_one(uint8_t *d, const uint8_t *h, const uint8_t *p) {
#if defined(__aarch64__) && defined(__ARM_NEON)
    // Read exactly 24 bytes from each object, even at the end of a page.
    uint8x16_t a = vld1q_u8(h);
    uint8x8_t b = vld1_u8(h + 16), c = vld1_u8(p);
    uint8x16_t e = vld1q_u8(p + 8);
    vst1q_u8(d, a);
    vst1q_u8(d + 16, vcombine_u8(b, c));
    vst1q_u8(d + 32, e);
#else
    memcpy(d, h, 24);
    memcpy(d + 24, p, 24);
#endif
}

// Validate and pack in a single walk. Reserve nothing speculatively. The
// acquired retired cursor gives a lower bound on released space. Crossing the
// physical end, needing more room, or unsupported writes take the normal
// rd_size / rq_take path, including any necessary drain or wrap record.
static inline uint8_t *rq_try_pack(uint8_t *ring, size_t capacity, uint64_t cursor, uint64_t retired,
                                   uint32_t op, uint32_t n, const VkWriteDescriptorSet *w) {
    if (!n || n > RD_MAX || retired > cursor || cursor - retired >= capacity) return NULL;
    size_t at = cursor % capacity, space = capacity - (size_t)(cursor - retired);
    if (space > capacity - at) space = capacity - at;
    space &= ~(size_t)15;
    const size_t header = sizeof(rq_hdr) + sizeof(a_updds);
    if (space < header + n * sizeof(rd_write)) return NULL;
    size_t left = space - header;
    if (left > RD_BYTES_MAX) left = RD_BYTES_MAX;
    uint8_t *r = ring + at, *d = r + header;
    for (uint32_t i = 0; i < n; ++i) {
        const VkWriteDescriptorSet *v = w + i;
        const size_t elem = rd_elem(v->descriptorType);
        if (!elem || v->pNext || left < sizeof(rd_write)) return NULL;
        const uint64_t bytes = elem * (uint64_t)v->descriptorCount;
        if (bytes > left - sizeof(rd_write)) return NULL;
        const uint8_t *p = bytes ? rd_src(v) : NULL;
        if (bytes && !p) return NULL;
        const uint8_t *h = (const uint8_t *)v + offsetof(VkWriteDescriptorSet, dstSet);
        if (bytes == 24) {
            rq_pack_one(d, h, p);
        } else {
            memcpy(d, h, sizeof(rd_write));
            if (bytes) memcpy(d + sizeof(rd_write), p, bytes);
        }
        d += sizeof(rd_write) + bytes;
        left -= sizeof(rd_write) + bytes;
    }
    const uint32_t size = ((uint32_t)(d - r) + 15u) & ~15u;
    *(rq_hdr *)(void *)r = (rq_hdr){op, size, VK_NULL_HANDLE};
    *(a_updds *)(void *)(r + sizeof(rq_hdr)) = (a_updds){n, 0};
    return r;
}
