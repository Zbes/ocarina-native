// Vulkan consecutive binding updates. stage_set fills its buffer infos
// and image infos consecutively, in layout order within each group. Build
// the write boundaries once from that layout, never from live resources.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan.h>

enum { SET_RUN_MAX = 16 };
typedef struct { uint16_t binding; uint8_t count, type; } set_run;
typedef struct {
    uint8_t n;
    set_run run[SET_RUN_MAX];
} set_run_plan;

static inline int set_run_buffer(VkDescriptorType t) {
    return t == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
}

// Input is sh_make's ordinary layout after binding 0, with no binding
// flags. Only complete, adjacent bindings with identical stages, type and
// no immutable samplers may share a write. A zero plan uses the old path.
static inline set_run_plan set_runs_make(const VkDescriptorSetLayoutBinding *b, uint32_t n) {
    set_run_plan p = {0};
    for (uint32_t i = 0; i < n; ++i) {
        const VkDescriptorSetLayoutBinding *v = b + i;
        VkDescriptorType t = v->descriptorType;
        uint32_t cnt = v->descriptorCount;
        if ((!set_run_buffer(t) && t != VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER &&
             t != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) || v->pImmutableSamplers ||
            v->binding > UINT16_MAX || !cnt || cnt > UINT8_MAX)
            return (set_run_plan){0};
        if (i && v->binding == b[i-1].binding + 1 && t == b[i-1].descriptorType &&
            v->stageFlags == b[i-1].stageFlags && cnt + p.run[p.n-1].count <= UINT8_MAX) {
            p.run[p.n-1].count += cnt;
        } else {
            if (p.n == SET_RUN_MAX) return (set_run_plan){0};
            p.run[p.n++] = (set_run){(uint16_t)v->binding, (uint8_t)cnt, (uint8_t)t};
        }
    }
    return p.n == n ? (set_run_plan){0} : p;
}

static inline void set_runs_write(const set_run_plan *p, VkWriteDescriptorSet *w,
                                  const VkDescriptorBufferInfo *buf, const VkDescriptorImageInfo *img) {
    for (unsigned i = 0; i < p->n; ++i) {
        const set_run r = p->run[i];
        VkDescriptorType t = (VkDescriptorType)r.type;
        const int buffer = set_run_buffer(t);
        w[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, VK_NULL_HANDLE,
            r.binding, 0, r.count, t, buffer ? NULL : img, buffer ? buf : NULL, NULL};
        if (buffer) buf += r.count;
        else img += r.count;
    }
}

// A truncated graphics c0 can only depend on storage rows that start
// inside that prefix. Include a partial last row conservatively.
static inline unsigned set_c0_rows(uint32_t base, size_t n) {
    size_t start = (size_t)base << 4;
    if (!base || start >= n) return 0;
    return n - start >= 256 ? 16 : (unsigned)((n - start + 15) >> 4);
}

// Only sampled draws get clocks. Keep the breakdown local until the
// caller commits the draw's sets phase, including any successful retry.
typedef struct { uint64_t last, ubo, ssbo, image, write; } set_phase;
static inline void set_phase_step(set_phase *p, uint64_t *bucket, uint64_t now) {
    if (now >= p->last) *bucket += now - p->last;
    p->last = now;
}
