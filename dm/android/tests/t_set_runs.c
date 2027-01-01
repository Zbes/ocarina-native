// Synthetic layouts and changing descriptors. No GPU or Vulkan loader needed.
#include <assert.h>
#include <stdio.h>
#include "../set_runs.h"
#include "../rec_desc.h"

enum { N = 32, MAX = 5 * N };
static VkDescriptorSetLayoutBinding layout[N];
static VkDescriptorBufferInfo buf[MAX + 1];
static VkDescriptorImageInfo img[MAX];
static uint32_t seed = 31337;
static uint32_t next(void) { seed = seed * 1664525u + 1013904223u; return seed; }
#define HANDLE(t,v) ((t)(uintptr_t)(v))

// Expand a packed recorder update according to the original layout and
// compare all destinations and values against the per-binding source.
static unsigned verify(unsigned n, unsigned support) {
    set_run_plan p = set_runs_make(layout, n);
    if (!p.n) return 0;
    assert(p.n < n && p.n <= SET_RUN_MAX);
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (unsigned j = 0; j < MAX; ++j) {
            buf[support + j] = (VkDescriptorBufferInfo){HANDLE(VkBuffer, next()), ((uint64_t)next() << 32) + j, next()};
            img[j] = (VkDescriptorImageInfo){HANDLE(VkSampler, next()), HANDLE(VkImageView, next()), VK_IMAGE_LAYOUT_GENERAL};
        }
        VkWriteDescriptorSet write[N + 1], copy[N + 1];
        if (support) write[0] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL,
            VK_NULL_HANDLE, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, NULL, buf, NULL};
        set_runs_write(&p, write + support, buf + support, img);
        _Alignas(16) uint8_t record[16384];
        size_t bytes = rd_size(p.n + support, write);
        assert(bytes && bytes <= sizeof record);
        rd_pack(record, p.n + support, write);
        rd_unpack(record, p.n + support, copy);
        if (support) assert(!copy[0].dstBinding && copy[0].descriptorCount == 1 && copy[0].pBufferInfo);
        unsigned k = 0, b = support, v = 0;
        for (unsigned j = 0; j < p.n; ++j) {
            const VkWriteDescriptorSet *w = copy + support + j;
            unsigned a = 0, binding = w->dstBinding;
            assert(k < n && !w->dstArrayElement && w->descriptorCount);
            VkShaderStageFlags stages = layout[k].stageFlags;
            while (a < w->descriptorCount) {
                assert(k < n && layout[k].binding == binding && layout[k].stageFlags == stages);
                assert(layout[k].descriptorType == w->descriptorType);
                ++binding;
                for (unsigned d = 0; d < layout[k].descriptorCount; ++d, ++a) {
                    assert(a < w->descriptorCount);
                    if (w->descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
                        w->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
                        assert(w->pBufferInfo && !w->pImageInfo);
                        const VkDescriptorBufferInfo *x = w->pBufferInfo + a;
                        assert(x->buffer == buf[b].buffer && x->offset == buf[b].offset && x->range == buf[b].range);
                        ++b;
                    } else {
                        assert(w->pImageInfo && !w->pBufferInfo);
                        const VkDescriptorImageInfo *x = w->pImageInfo + a;
                        assert(x->sampler == img[v].sampler && x->imageView == img[v].imageView && x->imageLayout == img[v].imageLayout);
                        ++v;
                    }
                }
                ++k;
            }
        }
        assert(k == n);
    }
    return n - p.n;
}

int main(void) {
    const VkDescriptorType types[] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE};
    for (unsigned i = 0; i < N; ++i)
        layout[i] = (VkDescriptorSetLayoutBinding){i+1, types[i/8], 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    assert(verify(N, 0) == 28 && verify(N, 1) == 28);
    assert(!set_runs_make(layout, 0).n && !set_runs_make(layout, 1).n);
    VkDescriptorSetLayoutBinding good = layout[1];
    layout[1].descriptorCount = 0; assert(!set_runs_make(layout, N).n);
    layout[1].descriptorCount = 256; assert(!set_runs_make(layout, N).n);
    layout[1].descriptorCount = 255; assert(set_runs_make(layout, N).n == 6);
    layout[1] = good;
    layout[1].binding = 65536; assert(!set_runs_make(layout, N).n);
    layout[1] = good;
    layout[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; assert(!set_runs_make(layout, N).n);
    layout[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER; assert(!set_runs_make(layout, N).n);
    layout[1] = good;
    VkSampler sampler = HANDLE(VkSampler, 3);
    layout[16].pImmutableSamplers = &sampler; assert(!set_runs_make(layout, N).n);
    layout[16].pImmutableSamplers = NULL;
    for (unsigned i = 2; i < N; ++i) layout[i].binding = i * 2;
    assert(!set_runs_make(layout, N).n);
    unsigned saved = 0;
    for (unsigned j = 0; j < 4096; ++j) {
        unsigned binding = 1, n = 2 + next() % (N - 1);
        for (unsigned i = 0; i < n; ++i) {
            binding += 1 + ((next() >> 16) % 4 == 0);
            layout[i] = (VkDescriptorSetLayoutBinding){binding, types[4*i/n], 1 + next()%5,
                (next() >> 16) % 8 == 1 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
        }
        saved += verify(n, j & 1);
    }
    assert(saved > 10000);
    for (unsigned base = 0; base < 128; ++base) for (unsigned n = 0; n <= 2048; ++n) {
        unsigned rows = 0;
        for (unsigned r = 0; r < 16; ++r) rows += base && (base+r)*16 < n;
        assert(set_c0_rows(base, n) == rows);
    }
    set_phase time = {.last = 10};
    set_phase_step(&time, &time.ubo, 11);
    set_phase_step(&time, &time.ssbo, 14);
    set_phase_step(&time, &time.image, 19);
    set_phase_step(&time, &time.write, 25);
    set_phase_step(&time, &time.ubo, 31);
    set_phase_step(&time, &time.write, 33);
    assert(time.ubo == 7 && time.ssbo == 3 && time.image == 5 && time.write == 8);
    assert(time.ubo + time.ssbo + time.image + time.write == time.last - 10);
    puts("PASS: consecutive writes match individual bindings through recorder packing and c0 prefix bounds");
    return 0;
}
