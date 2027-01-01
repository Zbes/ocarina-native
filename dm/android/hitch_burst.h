#pragma once
#include <stdint.h>
#include <stdlib.h>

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

// Diagnostic only: where the frames under the 100 ms hitch gate land.
// The 2027-01-01 Y700 logs put frame p95 at 43-49 ms with most slow
// frames explained by neither the game nor the GPU stage, a band the
// gate above never reports. Buckets are multiples of the 33.3 ms source
// frame: 40-50, 50-66.7, 66.7-83.3 and 83.3-100 ms, with over100 and the
// sample count as the denominator. peak_ms is the largest sample inside
// the band, so a pause cannot pose as a near-hitch. The owner logs one
// summary when dm_hitch_hist_note returns 1 (every 900 samples, about
// 30 s of source frames) and zeroes the struct. DM_HITCH_HIST=0 turns
// the counting off; the gate above is unaffected either way.
enum { DM_HITCH_HIST_BUCKETS = 4, DM_HITCH_HIST_EVERY = 900 };
typedef struct {
    unsigned samples;
    unsigned bucket[DM_HITCH_HIST_BUCKETS];
    unsigned over100;
    double peak_ms;
} dm_hitch_hist;

static inline int dm_hitch_hist_on(void) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("DM_HITCH_HIST");
        on = !(e && *e == '0');
    }
    return on;
}
static inline int dm_hitch_hist_note(dm_hitch_hist *h, double ms) {
    if (!dm_hitch_hist_on() || !(ms > 0.0)) return 0;
    ++h->samples;
    if (ms > 100.0) ++h->over100;
    else if (ms >= 40.0) {
        unsigned i = ms < 50.0 ? 0 : ms < 200.0 / 3 ? 1 : ms < 250.0 / 3 ? 2 : 3;
        ++h->bucket[i];
        if (ms > h->peak_ms) h->peak_ms = ms;
    }
    return h->samples >= DM_HITCH_HIST_EVERY;
}
