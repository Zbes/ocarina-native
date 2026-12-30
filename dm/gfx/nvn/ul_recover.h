// Android unlocked pacing. A delayed GPU query can be the most recent result
// for several game ticks. Only count it once towards three consecutive misses.
// CPU work can independently justify a miss, even with a stale GPU timestamp.
#pragma once
#include <stdint.h>
#include "nvn_fstep.h"
static inline double ul_late_sample(double cpu, double pipe, double gpu,
                                    uint64_t completed, uint64_t *last) {
    double busy = cpu > pipe ? cpu : pipe;
    if (completed && completed > *last) {
        *last = completed;
        if (gpu > busy) busy = gpu;
    }
    return busy;
}

// The pacer counts in physical refreshes. Keep the epoch's first period so
// fitting noise does not reset a window, but a genuine mode change does.
// Keep requested caps distinct even when both currently yield the same hold.
typedef struct {
    uint64_t period;
    int cap, request, minimum, fixed, movie, tdp;
} ul_epoch;
static inline int ul_epoch_changed(ul_epoch *last, ul_epoch next) {
    uint64_t a = last->period, b = next.period, d = a > b ? a-b : b-a;
    if ((!d || d * 200 < a) && next.cap == last->cap &&
        next.request == last->request && next.minimum == last->minimum &&
        next.fixed == last->fixed && next.movie == last->movie && next.tdp == last->tdp)
        return 0;
    *last = next;
    return 1;
}

// Never force a fast hold when a display has no reliable period. The
// tolerance includes 59.94 Hz and the small vsync fitting correction.
static inline int ul_measured(uint64_t period) {
    return period >= 4160000 && period <= 16800000;
}
static inline int ul_recovery_hold(ul_epoch e) {
    if (!ul_measured(e.period) || e.cap != 60 || e.request || e.fixed || e.movie || e.tdp)
        return 0;
    double hz = 1e9 / (double)e.period;
    if (e.minimum != nvn_fstep_cap_refreshes(hz,60)) return 0;
    return nvn_fstep_cap_refreshes(hz,30);
}

// If GPU clock telemetry is missing, try a shorter interval for at most
// 600 ms. Returning from a light screen is one opportunity. Another is a
// sustained, GPU-limited window close to fitting the next shorter hold.
// Do not try faster than the measured 30 FPS budget in either case.
typedef struct {
    uint64_t start, after;
    int from, to, bad, fit, seen, candidates;
} ul_probe;
static inline int ul_may_probe(int target, int other_trial, double scale, uint64_t now, uint64_t after) {
    return target > 0 && !other_trial && scale == 0 && now >= after;
}
static inline int ul_resume_trial(ul_epoch e, int target, int prior, int proposed,
                                  uint64_t now, uint64_t end) {
    return target && e.period && prior >= e.minimum && prior <= target && proposed > target &&
           proposed <= 2*target+1 && proposed <= (int)(76000000ull / e.period) &&
           end && now >= end &&
           now - end < 1000000000ull;
}

// Require fresh GPU evidence, measured CPU headroom and a feasible gain.
// At most one refresh is borrowed in this path, and only from slow holds.
static inline int ul_room(int target, int h, double gpu, double pipe, double busy,
                          double cpu, double shown) {
    return target && h > target && h <= 2*target && shown <= h+1 &&
           gpu >= h-1-FSTEP_LATE && gpu <= (h-1)*1.125 &&
           cpu <= gpu+FSTEP_LATE && pipe < h-1-FSTEP_LATE &&
           busy > 0 && busy < h-1-FSTEP_LATE;
}
static inline int ul_window_ready(int n, int candidates) {
    return n >= 8 && candidates*10 >= n*9;
}
static inline void ul_probe_start(ul_probe *p, int from, int to, uint64_t now) {
    *p = (ul_probe){.start=now, .after=now+15000000000ull, .from=from, .to=to};
}
enum { UL_WAIT, UL_KEPT, UL_BACK };
static inline int ul_probe_tick(ul_probe *p, uint64_t now, double shown, int valid, double cost) {
    if (now < p->start || now-p->start >= 1000000000ull) return UL_BACK;
    p->bad = shown > p->from+1 ? p->bad+1 : 0;
    if (p->bad >= 3) return UL_BACK;
    // Measure only recent complete frames, not the initial clock ramp.
    p->fit = ((p->fit << 1) | (valid && cost <= p->to+FSTEP_LATE &&
                              shown <= p->to+1)) & 63;
    if (p->seen < 6) ++p->seen;
    if (now-p->start < 600000000ull) return UL_WAIT;
    int n = 0;
    for (int bits = p->fit; bits; bits >>= 1) n += bits & 1;
    return p->seen == 6 && n >= 4 ? UL_KEPT : UL_BACK;
}
