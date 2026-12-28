// Metadata only. A two-channel attachment is not evidence of motion vectors.
// Count matching pass occurrences and storage bindings, not distinct images.
// No Vulkan handles or identifiers survive a call, even across missed frames.
#ifndef OC_TEMPORAL_PROBE_H
#define OC_TEMPORAL_PROBE_H
#include <stdint.h>

typedef struct {
    unsigned passes, depth, rg, paired, cs_rg;
    unsigned first_depth_fmt, first_rg_fmt, first_cs_fmt, rg_slots;
} oc_tp_stats;

typedef struct {
    uint64_t target;
    uint32_t w, h;
    oc_tp_stats stats;
} oc_tp_probe;

static inline int oc_tp_matches(const oc_tp_probe *p, uint32_t w, uint32_t h, unsigned level) {
    return level < 32 && (w >> level) == p->w && (h >> level) == p->h;
}

static inline void oc_tp_pass(oc_tp_probe *p, unsigned depth, unsigned rg, unsigned slots) {
    oc_tp_stats *s = &p->stats;
    ++s->passes;
    if (depth && !s->depth++) s->first_depth_fmt = depth;
    if (rg && !s->rg++) s->first_rg_fmt = rg;
    if (depth && rg) ++s->paired;
    s->rg_slots |= slots;
}

static inline void oc_tp_storage(oc_tp_probe *p, unsigned rg) {
    if (rg && !p->stats.cs_rg++) p->stats.first_cs_fmt = rg;
}

// Learn dimensions from the validated scene dispatch. Only report passes from
// the scheduled present, up to its first such dispatch. Never reuse stale data.
static inline int oc_tp_finish(oc_tp_probe *p, uint64_t frame, uint32_t w, uint32_t h, oc_tp_stats *out) {
    if (!frame || !w || !h || frame < p->target) return 0;
    int ready = frame == p->target && w == p->w && h == p->h;
    if (ready) *out = p->stats;
    *p = (oc_tp_probe){.target = frame + (ready ? 300 : 1), .w = w, .h = h};
    return ready;
}
#endif
