// Byte-for-byte equivalence with the existing R_UPDDS wire format.
#include <assert.h>
#include <stdio.h>
#include "../rec_pack.h"

enum { TEST_OP = 27, RING = 1 << 16, HEAD = sizeof(rq_hdr) + sizeof(a_updds) };
_Alignas(16) static uint8_t ring[RING], reference[RING];
static VkWriteDescriptorSet wr[RD_MAX + 1];
static VkDescriptorBufferInfo bi[RD_MAX][5];
static VkDescriptorImageInfo ii[RD_MAX][5];
static VkBufferView bv[RD_MAX][5];
static uint32_t state = 0x17fa8012u;
static uint32_t rnd(void) { state = state * 1664525u + 1013904223u; return state; }
#define H(type, val) ((type)(uintptr_t)(val))

static void build(uint32_t n, int singles) {
    for (uint32_t i = 0; i < n; ++i) {
        VkDescriptorType t = (VkDescriptorType)(rnd() % 11);
        if (singles && (t == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER ||
                        t == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER))
            t = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        wr[i] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = H(VkDescriptorSet, i + 1), .dstBinding = rnd(),
            .dstArrayElement = rnd(), .descriptorType = t,
            .descriptorCount = singles ? 1u : rnd() % 6,
        };
        for (uint32_t j = 0; j < wr[i].descriptorCount; ++j) {
            bi[i][j] = (VkDescriptorBufferInfo){H(VkBuffer, rnd()), rnd(), rnd()};
            ii[i][j] = (VkDescriptorImageInfo){H(VkSampler, rnd()), H(VkImageView, rnd()), VK_IMAGE_LAYOUT_GENERAL};
            bv[i][j] = H(VkBufferView, rnd());
        }
        if (rd_elem(t) == sizeof(VkBufferView)) wr[i].pTexelBufferView = bv[i];
        else if (t <= VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || t == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT) wr[i].pImageInfo = ii[i];
        else wr[i].pBufferInfo = bi[i];
    }
}

static void check(uint32_t n, uint32_t at, uint32_t free_bytes) {
    const uint64_t cursor = 17ull * RING + at;
    const size_t bytes = rd_size(n, wr);
    assert(bytes);
    const size_t record = (HEAD + bytes + 15) & ~(size_t)15;
    assert(record < RING);
    const uint32_t room = free_bytes < RING - at ? free_bytes : RING - at;
    memset(ring, 0x57, sizeof ring);
    memset(reference, 0x57, sizeof reference);
    uint8_t *p = rq_try_pack(ring, RING, cursor, cursor - (RING - free_bytes), TEST_OP, n, wr);
    assert((p != NULL) == (record <= room));
    // A failed attempt may only touch free bytes before wrap. The write
    // cursor is unchanged, so no failed record enters the consumer's view.
    assert(!memcmp(ring, reference, at));
    assert(!memcmp(ring + at + room, reference, RING - at - room));
    if (!p) return;
    assert(p == ring + at);
    rq_hdr *h = (void *)p;
    a_updds *args = (void *)(h + 1);
    assert(h->fn == TEST_OP && h->n == record && !h->cb && args->n == n && !args->pad);
    rd_pack(reference, n, wr);
    assert(!memcmp(p + HEAD, reference, bytes));
    // The recorder must see the original even after the caller reuses
    // every source array, including a 3-element texel-buffer payload.
    memset(wr, 0, n * sizeof *wr);
    memset(bi, 0, n * sizeof *bi);
    memset(ii, 0, n * sizeof *ii);
    memset(bv, 0, n * sizeof *bv);
    VkWriteDescriptorSet copy[RD_MAX];
    rd_unpack(p + HEAD, n, copy);
    assert(rd_size(n, copy) == bytes);
    _Alignas(16) static uint8_t roundtrip[RING];
    rd_pack(roundtrip, n, copy);
    assert(!memcmp(reference, roundtrip, bytes));
}

static void invalid(void) {
    build(2, 1);
    assert(!rq_try_pack(ring, RING, 0, 0, TEST_OP, 0, wr));
    assert(!rq_try_pack(ring, RING, 0, 0, TEST_OP, RD_MAX + 1, wr));
    assert(!rq_try_pack(ring, RING, RING, 0, TEST_OP, 2, wr));
    assert(!rq_try_pack(ring, RING, 0, 16, TEST_OP, 2, wr));
    wr[1].pNext = wr;
    assert(!rq_try_pack(ring, RING, 0, 0, TEST_OP, 2, wr));
    wr[1].pNext = NULL;
    wr[1].descriptorType = VK_DESCRIPTOR_TYPE_MAX_ENUM;
    assert(!rq_try_pack(ring, RING, 0, 0, TEST_OP, 2, wr));
    wr[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    wr[1].pBufferInfo = NULL;
    assert(!rq_try_pack(ring, RING, 0, 0, TEST_OP, 2, wr));
    wr[1].pBufferInfo = bi[1];
    wr[1].descriptorCount = UINT32_MAX;
    assert(!rq_try_pack(ring, RING, 0, 0, TEST_OP, 2, wr));
    wr[1].descriptorCount = RD_BYTES_MAX / sizeof(VkDescriptorBufferInfo);
    _Alignas(16) static uint8_t big[RD_BYTES_MAX * 2];
    assert(!rq_try_pack(big, sizeof big, 0, 0, TEST_OP, 2, wr));
}

int main(void) {
    invalid();
    for (uint32_t k = 0; k < 4096; ++k) {
        uint32_t n = 1 + ((rnd() >> 17) % RD_MAX);
        build(n, (int)(k & 1));
        uint32_t size = (uint32_t)((HEAD + rd_size(n, wr) + 15) & ~(size_t)15);
        switch (k % 5) {
            case 0: check(n, RING - size, size); break;
            case 1: check(n, RING - size + 16, RING); break;
            case 2: check(n, 0, size - 16); break;
            case 3: check(n, 32, size); break;
            default: check(n, rnd() % (RING / 16) * 16, RING); break;
        }
    }
    puts("PASS: 4096 byte-exact recorder descriptor cases, bounded wrap, overwrite and direct fallbacks");
    return 0;
}
