// Included by gfx_vk_draw.inc. Only the replay thread touches these entries.
// stage_set has already resolved uploads, barriers and all per-draw side effects.
// No borrowed descriptor pointers survive the call, and no set is ever rewritten.
#pragma once

enum { SET_REPEAT_WORDS = 96, SET_REPEAT_SLOTS = 16, SET_REPEAT_WAYS = 4 };
typedef struct {
    uint64_t seq;
    VkDescriptorSetLayout layout;
    VkDescriptorSet set;
    uint32_t words;
    uint64_t tag;
    uint64_t *key;
} set_repeat_entry;

// One extra bank is the scratch key. On insertion the victim trades its
// storage for scratch, so there is no memcpy of the descriptor contents.
typedef struct {
    set_repeat_entry recent[SET_REPEAT_WAYS];
    uint64_t banks[SET_REPEAT_WAYS + 1][SET_REPEAT_WORDS];
    uint64_t *scratch;
    unsigned head;
} set_repeat_bucket;

static int set_history_on(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("DM_VK_SET_HISTORY");
        enabled = !(e && *e == '0');
    }
    return enabled;
}

static int set_repeat_on(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("DM_VK_SET_REPEAT");
        enabled = !vk_safe() && !(e && *e == '0');
    }
    return enabled;
}

// A material change can interleave A/B/A writes to the same layout.
// The short tag rejects mismatches only. A hit must pass exact comparison
// including the full-width buffer offsets, ranges, image layouts and views.
static _Atomic unsigned long long g_set_history_hits;
static _Atomic unsigned long long g_set_repeat_results[2];
static set_repeat_entry *set_repeat_probe(const vshader *s, int tf, int invalid, int dynamic,
                                          uint64_t seq, uint64_t dseq,
                                          const VkWriteDescriptorSet *wr, uint32_t nw) {
    static set_repeat_bucket slots[2][SET_REPEAT_SLOTS];
    if (tf || invalid || dynamic || s->ndyn || !seq || seq != dseq || !s->dsl ||
        !((s->stage == SH_VS && s->set == 0) || (s->stage == SH_PS && s->set == 1)) ||
        !nw || nw > SET_REPEAT_WORDS / 2 || !set_repeat_on()) return NULL;
    uint64_t id = (uint64_t)s->dsl;
    const int history = set_history_on();
    unsigned mask = history ? SET_REPEAT_SLOTS - 1 : 7;
    set_repeat_bucket *bkt = &slots[s->set][(id ^ (id >> 5) ^ (id >> 11)) & mask];
    if (!bkt->scratch) {
        for (unsigned j = 0; j < SET_REPEAT_WAYS; ++j) bkt->recent[j].key = bkt->banks[j];
        bkt->scratch = bkt->banks[SET_REPEAT_WAYS];
    }
    uint64_t *key = bkt->scratch;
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
    const uint64_t tag = key[1] ^ (key[n / 2] << 7) ^ key[n - 1] ^ (key[n > 2 ? 2 : 0] << 1);
    const unsigned ways = history ? SET_REPEAT_WAYS : 1;
    for (unsigned j = 0; j < ways; ++j) {
        set_repeat_entry *e = &bkt->recent[(bkt->head - j) & (SET_REPEAT_WAYS - 1)];
        if (e->seq != seq || !e->set || e->layout != s->dsl || e->words != n || e->tag != tag)
            continue;
        if (!memcmp(e->key, key, n * sizeof *key)) {
            atomic_fetch_add_explicit(&g_set_repeat_results[1], 1, memory_order_relaxed);
            if (j) atomic_fetch_add_explicit(&g_set_history_hits, 1, memory_order_relaxed);
            return e;
        }
    }
    atomic_fetch_add_explicit(&g_set_repeat_results[0], 1, memory_order_relaxed);
    bkt->head = (bkt->head + 1) & (ways - 1);
    set_repeat_entry *next = &bkt->recent[bkt->head];
    bkt->scratch = next->key;
    next->key = key;
    next->seq = seq;
    next->layout = s->dsl;
    next->words = n;
    next->tag = tag;
    next->set = VK_NULL_HANDLE; // only stage_set publishes a successfully written set
    return next;
}

static void set_repeat_stat(unsigned long long frame) {
    static unsigned long long last;
    if (frame <= last) return;
    unsigned long long hits = atomic_exchange_explicit(&g_set_repeat_results[1], 0, memory_order_relaxed);
    unsigned long long misses = atomic_exchange_explicit(&g_set_repeat_results[0], 0, memory_order_relaxed);
    unsigned long long back = atomic_exchange_explicit(&g_set_history_hits, 0, memory_order_relaxed);
    LOG("[perf] set_repeat_frames=%llu reused=%llu misses=%llu history_hits=%llu", frame - last, hits, misses, back);
    last = frame;
}
