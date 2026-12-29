#pragma once
#include <stdint.h>
#include <stddef.h>

// The 128 KiB file advice path stays the default for isolated faults.
// Only while faults cluster, spend a second existing ticket to cover
// another complete group of pages, inside the same live file piece.
enum { UP_LEAD_PAIR = 45, UP_LEAD_DURATION = 60 };

typedef struct {
    uint64_t last;
    int valid;
} up_lead_state;

// Replay alone collects the samples. An earlier warning uses the baseline
// already taken by vt_upload_, never an extra sample on fast uploads.
static inline int up_lead_early(int enabled, int sampled, uint64_t elapsed) {
    return enabled && sampled && elapsed >= 4000000 && elapsed < 8000000;
}
static inline uint64_t up_lead_fault(up_lead_state *s, uint64_t frame, long faults) {
    if (faults < 1) return 0;
    int paired = s->valid && frame >= s->last && frame - s->last <= UP_LEAD_PAIR;
    s->last = frame;
    s->valid = 1;
    if (!paired && faults == 1) return 0;
    return frame > UINT64_MAX - UP_LEAD_DURATION ? UINT64_MAX : frame + UP_LEAD_DURATION;
}

// Initial coverage for large block-linear 2D arrays, before any fault
// sample. Match the layer and stride bounds of the wide array copier.
// Never speculatively read an entire texture, or grant a fault window.
static inline int up_cold_array(uint64_t size, uint64_t layer, uint32_t layers) {
    return size > (8u << 20) && size <= (256u << 20) &&
           layers >= 64 && layers <= 2048 && layer && layer <= (1u << 20) &&
           size == layer * layers;
}

// Called only after up_hint_span has validated the full texture and
// aligned the first request. Never extend over a partial final page.
static inline size_t up_lead_range(uint64_t size, uint64_t start, uint64_t aligned,
                                   size_t page, size_t first) {
    if (first != UP_HINT_LIMIT || size <= first || size > (256u << 20) ||
        !page || (page & (page - 1)) || page > UP_HINT_MIN ||
        aligned < start || aligned - start >= page || (aligned & (page - 1))) return first;
    size_t available = (size_t)(size - (aligned - start)) & ~(page - 1);
    size_t n = available > 2u * UP_HINT_LIMIT ? 2u * UP_HINT_LIMIT : available;
    if (n <= first || aligned > (uint64_t)INT64_MAX - n) return first;
    return n;
}

// Limit the general fault-burst path to smaller textures as before.
static inline size_t up_lead_bytes(uint64_t size, uint64_t layer, uint64_t start,
                                   uint64_t aligned, size_t page, size_t first) {
    if (size > (8u << 20) || (size > (2u << 20) && (!layer || layer > (1u << 20)))) return first;
    return up_lead_range(size, start, aligned, page, first);
}
