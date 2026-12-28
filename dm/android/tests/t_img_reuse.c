// Verify the accelerated search against the legacy allocator. No driver needed.
#include <assert.h>
#include <stdio.h>
#include "../img_reuse.h"

static unsigned queries;
static VkMemoryRequirements answer;
static void VKAPI_CALL fake_query(VkDevice dev, const VkImageMemoryRequirementsInfo2 *in,
                                  VkMemoryRequirements2 *out) {
    assert(dev == VK_NULL_HANDLE);
    assert(in->sType == VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2);
    assert(in->image == (VkImage)(uintptr_t)(queries + 1));
    assert(out->sType == VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2);
    VkMemoryDedicatedRequirements *d = out->pNext;
    assert(d && d->sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS);
    d->requiresDedicatedAllocation = queries == 1;
    d->prefersDedicatedAllocation = queries == 2;
    out->memoryRequirements = answer;
    ++queries;
}

static void test_query(void) {
    VkMemoryRequirements out = {0};
    assert(ih_query2(NULL, VK_NULL_HANDLE, VK_NULL_HANDLE, &out) < 0);
    for (unsigned i = 0; i < 3; ++i) {
        answer = (VkMemoryRequirements){.size = 1024u << i, .alignment = 32u << i, .memoryTypeBits = 8u << i};
        int dedicated = ih_query2(fake_query, VK_NULL_HANDLE, (VkImage)(uintptr_t)(i + 1), &out);
        assert(queries == i + 1 && dedicated == (i != 0));
        assert(out.size == answer.size && out.alignment == answer.alignment && out.memoryTypeBits == answer.memoryTypeBits);
    }
    answer.memoryTypeBits = 0;
    assert(ih_query2(fake_query, VK_NULL_HANDLE, (VkImage)(uintptr_t)4, &out) < 0);
    assert(out.memoryTypeBits == 32);
    assert(ih_query2(fake_query, VK_NULL_HANDLE, (VkImage)(uintptr_t)5, NULL) == 0);
}

static uint32_t rnd(void) {
    static uint32_t state = 747;
    state = state * 1664525u + 1013904223u;
    return state >> 8;
}

static void test_ranges(void) {
    ih_range ranges[] = {{1, 512}, {1024, 768}, {2048, 512}, {3072, 512}};
    ih_list l = {.r = ranges, .n = 4};
    uint64_t left;
    assert(ih_reuse_best(&l, 512, 256, &left) == 2 && !left);
    assert(ih_reuse_best(&l, 768, 256, &left) == 1 && !left);
    assert(ih_reuse_best(&l, 769, 256, &left) == -1);
    assert(ih_init(&l, 32u << 20));
    uint64_t offsets[96], sizes[96];
    unsigned live = 0;
    for (unsigned i = 0; i < 30000; ++i) {
        if (live == 96 || (live && rnd() % 2)) {
            unsigned j = rnd() % live;
            assert(ih_put(&l, offsets[j], sizes[j]));
            --live;
            offsets[j] = offsets[live];
            sizes[j] = sizes[live];
            continue;
        }
        uint64_t size = 1 + rnd() % (1024u << 10);
        uint64_t a = i % 17 ? 1u << (rnd() % 17) : 192;
        uint64_t baseline;
        int old = ih_best(&l, size, a, &baseline);
        int fast = ih_reuse_best(&l, size, a, &left);
        assert(fast == old && left == baseline);
        if (fast < 0) continue;
        uint64_t off = ih_take(&l, fast, size, a);
        assert(off != UINT64_MAX && !(off % a));
        offsets[live] = off;
        sizes[live++] = size;
    }
    for (unsigned i = 0; i < live; ++i) assert(ih_put(&l, offsets[i], sizes[i]));
    assert(l.n == 1 && l.free == l.size);
    ih_done(&l);
}

static void test_spares(void) {
    assert(!ih_spare_better(126, 1, 100, 2, 0));
    assert(ih_spare_better(125, 1, 100, 2, 0));
    assert(!ih_spare_better(125, 1, 100, 2, 125));
    assert(!ih_spare_better(100, 0, 100, 2, 0));
    assert(ih_spare_better(100, 31, 100, 1u << 31, 125));
    uint64_t sizes[193];
    uint32_t types[193];
    for (unsigned j = 0; j < 1000; ++j) {
        uint64_t best = 0;
        uint32_t mask = rnd();
        int pick = -1;
        for (int i = 0; i < 193; ++i) {
            sizes[i] = 90 + rnd() % 60;
            types[i] = rnd() % 34;
            if (ih_spare_better(sizes[i], types[i], 100, mask, best)) {
                pick = i;
                best = sizes[i];
            }
        }
        assert(pick == spare_pick(sizes, types, 193, 100, mask));
    }
}

int main(void) {
    test_query();
    test_ranges();
    test_spares();
    puts("Image requirements and best-fit reuse checks passed");
    return 0;
}
