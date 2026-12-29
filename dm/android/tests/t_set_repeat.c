// Compile against Vulkan headers, no loader or GPU. Exercise the same cache the replay uses.
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#define LOG(...) ((void)printf(__VA_ARGS__))
#define H(type, n) ((type)(uintptr_t)(n))
enum { SH_VS, SH_PS, SH_CS };
typedef struct { int stage, set, ndyn; VkDescriptorSetLayout dsl; } vshader;
static int safe;
static int vk_safe(void) { return safe; }
#include "../set_repeat.h"

int main(int argc, char **argv) {
    safe = argc > 1 && !strcmp(argv[1], "safe");
    vshader vs = {SH_VS, 0, 0, H(VkDescriptorSetLayout, 65)};
    vshader ps = {SH_PS, 1, 0, vs.dsl};
    VkDescriptorBufferInfo b = {H(VkBuffer, 21), 1024, 256};
    VkDescriptorImageInfo ii[2] = {
        {H(VkSampler, 3), H(VkImageView, 50), VK_IMAGE_LAYOUT_GENERAL},
        {H(VkSampler, 4), H(VkImageView, 51), VK_IMAGE_LAYOUT_GENERAL}
    };
    VkBufferView t[2] = {H(VkBufferView, 12), H(VkBufferView, 13)};
    VkWriteDescriptorSet w[] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, VK_NULL_HANDLE, 1, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, NULL, &b, NULL},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, VK_NULL_HANDLE, 4, 0, 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, ii, NULL, NULL},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, VK_NULL_HANDLE, 7, 0, 2, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, NULL, NULL, t}
    };
    uint64_t seq = 1;
    const VkDescriptorSet a = H(VkDescriptorSet, 33);
    const VkDescriptorSet z = H(VkDescriptorSet, 34);
    set_repeat_entry *entry;
#define PROBE(sh) set_repeat_probe(&(sh), 0, 0, 0, seq, seq, w, 3)
#define SAVE() do { entry = PROBE(vs); assert(entry && !entry->set); entry->set = a; } while (0)
    if (argc > 1) {
        assert(!PROBE(vs));
        puts("PASS: disabled or safe mode");
        return 0;
    }
    assert(!set_repeat_probe(&vs, 1, 0, 0, seq, seq, w, 3));
    assert(!set_repeat_probe(&vs, 0, 1, 0, seq, seq, w, 3));
    assert(!set_repeat_probe(&vs, 0, 0, 1, seq, seq, w, 3));
    assert(!set_repeat_probe(&vs, 0, 0, 0, 0, 0, w, 3));
    assert(!set_repeat_probe(&vs, 0, 0, 0, seq + 1, seq, w, 3));
    assert(!set_repeat_probe(&vs, 0, 0, 0, seq, seq, w, 0));
    vshader other = vs;
    other.ndyn = 1; assert(!PROBE(other));
    other.ndyn = 0; other.set = 1; assert(!PROBE(other));
    other.set = 0; other.stage = SH_CS; assert(!PROBE(other));
    entry = PROBE(vs); assert(entry && !entry->set); // ds_get failed, no publication
    SAVE();
    entry = PROBE(ps); assert(entry && !entry->set); entry->set = z;
    assert(PROBE(vs)->set == a && PROBE(ps)->set == z);
    // Identical values in different storage are still a hit.
    VkDescriptorBufferInfo copy = b;
    w[0].pBufferInfo = &copy;
    assert(PROBE(vs)->set == a);
    copy.offset += UINT64_C(1) << 32; SAVE();
    copy.range++; SAVE();
    copy.buffer = H(VkBuffer, 31); SAVE();
    w[0].dstBinding++; SAVE();
    w[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; SAVE();
    ii[1].imageView = H(VkImageView, 99); SAVE();
    ii[1].sampler = H(VkSampler, 7); SAVE();
    ii[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; SAVE();
    t[1] = H(VkBufferView, 9); SAVE();
    w[2].descriptorCount = 1; SAVE();
    w[2].descriptorCount = UINT32_MAX; assert(!PROBE(vs));
    w[2].descriptorCount = 1; w[2].pNext = t; assert(!PROBE(vs));
    w[2].pNext = NULL; w[2].dstArrayElement = 1; assert(!PROBE(vs));
    w[2].dstArrayElement = 0; assert(PROBE(vs)->set == a);
    // Layout collision and a recycled chunk must both miss.
    vs.dsl = H(VkDescriptorSetLayout, 65 + 8); SAVE();
    seq++; SAVE();
    w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    assert(!PROBE(vs));
    assert(atomic_load(&g_set_repeat_results[1]) == 4);
    set_repeat_stat(300);
    assert(!atomic_load(&g_set_repeat_results[1]) && !atomic_load(&g_set_repeat_results[0]));
    // A/B/C/D on one layout. Vary a word outside the tag and verify that
    // full comparison still distinguishes the sets after every rotation.
    w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    seq++;
    for (unsigned i = 0; i < 4; ++i) {
        ii[1].imageView = H(VkImageView, 100 + i);
        entry = PROBE(vs); assert(entry && !entry->set);
        entry->set = H(VkDescriptorSet, 400 + i);
    }
    if (set_history_on()) {
        for (unsigned i = 0; i < 4; ++i) {
            ii[1].imageView = H(VkImageView, 100 + i);
            assert(PROBE(vs)->set == H(VkDescriptorSet, 400 + i));
        }
        assert(atomic_load(&g_set_history_hits) == 3);
        ii[1].imageView = H(VkImageView, 110);
        assert(!PROBE(vs)->set); // simulate descriptor allocation failure
        ii[1].imageView = H(VkImageView, 102);
        assert(PROBE(vs)->set == H(VkDescriptorSet, 402));
        ii[1].imageView = H(VkImageView, 110);
        assert(!PROBE(vs)->set);
        ii[1].imageView = H(VkImageView, 103);
        seq++;
        assert(!PROBE(vs)->set);
    } else {
        ii[1].imageView = H(VkImageView, 102);
        assert(!PROBE(vs)->set);
        assert(!atomic_load(&g_set_history_hits));
    }
    set_repeat_stat(600);
    assert(!atomic_load(&g_set_history_hits));
    puts(" PASS: static VS and PS set reuse is scoped to the chunk and full descriptor contents");
    return 0;
}
