// Included by gfx_vk_draw.inc. Only the replay thread touches these entries.
// stage_set has already resolved uploads, barriers and all per-draw side effects.
// No borrowed descriptor pointers survive the call, and no set is ever rewritten.
#pragma once

enum { SET_REPEAT_WORDS = 96, SET_REPEAT_SLOTS = 8 };
typedef struct {
    uint64_t seq;
    VkDescriptorSetLayout layout;
    VkDescriptorSet set;
    uint32_t words, active;
    uint64_t key[2][SET_REPEAT_WORDS];
} set_repeat_entry;

static int set_repeat_on(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("DM_VK_SET_REPEAT");
        enabled = !vk_safe() && !(e && *e == '0');
    }
    return enabled;
}

// A tiny direct-mapped cache for ordinary vertex and fragment sets. Index only
// by layout, then compare the full writes, including actual buffer offsets.
// The inactive bank doubles as scratch, so replacing an entry needs no copy.
static _Atomic unsigned long long g_set_repeat_results[2];
static set_repeat_entry *set_repeat_probe(const vshader *s, int tf, int invalid, int dynamic,
                                          uint64_t seq, uint64_t dseq,
                                          const VkWriteDescriptorSet *wr, uint32_t nw) {
    static set_repeat_entry slots[2][SET_REPEAT_SLOTS];
    if (tf || invalid || dynamic || s->ndyn || !seq || seq != dseq || !s->dsl ||
        !((s->stage == SH_VS && s->set == 0) || (s->stage == SH_PS && s->set == 1)) ||
        !nw || nw > SET_REPEAT_WORDS / 2 || !set_repeat_on()) return NULL;
    uint64_t id = (uint64_t)s->dsl;
    set_repeat_entry *e = &slots[s->set][(id ^ (id >> 5) ^ (id >> 11)) & (SET_REPEAT_SLOTS - 1)];
    uint64_t *key = e->key[!e->active];
    uint32_t n = 0;
    for (uint32_t i = 0; i < nw; i++) {
        const VkWriteDescriptorSet *w = &wr[i];
        uint32_t k = w->descriptorCount;
        if (w->sType != VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET || w->pNext || w->dstArrayElement || !k || n >= SET_REPEAT_WORDS ||
            k > (SET_REPEAT_WORDS - n - 1) / 3) return NULL;
        // All accepted types fit in 16 bits, as do counts under the cap.
        key[n++] = (uint64_t)w->dstBinding << 32 | (uint64_t)w->descriptorType << 16 | k;
        switch (w->descriptorType) {
        case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
            if (!w->pBufferInfo) return NULL;
            for (uint32_t j = 0; j < k; j++) {
                const VkDescriptorBufferInfo *b = &w->pBufferInfo[j];
                key[n++] = (uint64_t)b->buffer;
                key[n++] = b->offset;
                key[n++] = b->range;
            }
            break;
        case VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
        case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:
            if (!w->pImageInfo) return NULL;
            for (uint32_t j = 0; j < k; j++) {
                const VkDescriptorImageInfo *v = &w->pImageInfo[j];
                key[n++] = (uint64_t)v->sampler;
                key[n++] = (uint64_t)v->imageView;
                key[n++] = (uint64_t)v->imageLayout;
            }
            break;
        case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
        case VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            if (!w->pTexelBufferView) return NULL;
            for (uint32_t j = 0; j < k; j++) key[n++] = (uint64_t)w->pTexelBufferView[j];
            break;
        default: return NULL;
        }
    }
    int same = e->seq == seq && e->layout == s->dsl && e->set && e->words == n &&
               !memcmp(e->key[e->active], key, n * sizeof *key);
    atomic_fetch_add_explicit(&g_set_repeat_results[same], 1, memory_order_relaxed);
    if (!same) {
        e->active ^= 1;
        e->seq = seq;
        e->layout = s->dsl;
        e->words = n;
        e->set = VK_NULL_HANDLE;   // published only after ds_get and the write succeed
    }
    return e;
}

static void set_repeat_stat(unsigned long long frame) {
    static unsigned long long last;
    if (frame <= last) return;
    unsigned long long hits = atomic_exchange_explicit(&g_set_repeat_results[1], 0, memory_order_relaxed);
    unsigned long long misses = atomic_exchange_explicit(&g_set_repeat_results[0], 0, memory_order_relaxed);
    LOG("[perf] set_repeat_frames=%llu reused=%llu misses=%llu", frame - last, hits, misses);
    last = frame;
}
