#pragma once
#include <stdint.h>

// One gate per stream, accessed by that stream's existing owner. The NVN
// sample uses the original frame time, even when its GPU result arrives
// eight frames later. No clock reads, allocations or GPU queries here.
typedef struct {
    unsigned count;
    uint64_t frame;
    double peak_ms;
} dm_hitch_skips;

typedef struct {
    double next_s[3], last_s;
    dm_hitch_skips skipped;
} dm_hitch_gate;

enum { DM_HITCH_SKIP, DM_HITCH_FIRST, DM_HITCH_SEVERE, DM_HITCH_CRITICAL, DM_HITCH_TAIL };

// Each detail slot may fire at most once in a rolling second. The first
// sample over 100 ms cannot hide a second >=250 ms or a third >=500 ms.
// A suppressed burst contributes its largest frame ID and value to the
// next detail, or one summary after a second without another hitch.
static inline int dm_hitch_step(dm_hitch_gate *g, double now_s, uint64_t frame,
                                double ms, dm_hitch_skips *out) {
    if (!(ms > 100.0) && !g->skipped.count) return DM_HITCH_SKIP;
    if (now_s < g->last_s) *g = (dm_hitch_gate){0};
    if (!(ms > 100.0)) {
        if (!g->skipped.count || now_s < g->last_s + 1.0) return DM_HITCH_SKIP;
        *out = g->skipped;
        g->skipped = (dm_hitch_skips){0};
        return DM_HITCH_TAIL;
    }
    g->last_s = now_s;
    unsigned lanes = ms >= 500.0 ? 3 : ms >= 250.0 ? 2 : 1;
    for (unsigned i = 0; i < lanes; ++i) {
        if (now_s < g->next_s[i]) continue;
        g->next_s[i] = now_s + 1.0;
        *out = g->skipped;
        g->skipped = (dm_hitch_skips){0};
        return DM_HITCH_FIRST + (int)i;
    }
    if (g->skipped.count < UINT32_MAX) ++g->skipped.count;
    if (ms > g->skipped.peak_ms) {
        g->skipped.peak_ms = ms;
        g->skipped.frame = frame;
    }
    return DM_HITCH_SKIP;
}
