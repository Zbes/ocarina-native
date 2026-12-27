#pragma once
#include <stdint.h>

// Optional guard for a 30 fps source with motion interpolation. Observe
// real arrivals only, never the requested display grid or generated frames.
// Each sample reads existing completed GPU timestamps without a queue wait.
typedef struct {
    uint64_t last, span, probe;
    unsigned n, late, pairs, slow, ready;
    int hold;
    double mean_ms, gpu_ms;
} fg_load;

// A panel where 30 fps cannot be scheduled exactly (e.g. a 50 Hz panel)
// must not trigger protection simply because the cap rounded down.
static inline int fg_load_eligible(int cap, uint64_t refresh) {
    if (cap != 30 || refresh > 17000000) return 0;
    if (!refresh) return 1; // host pacing
    uint64_t period = (33333333 + refresh / 2) / refresh * refresh;
    return period >= 32700000 && period <= 34000000;
}

static inline int fg_load_tick(fg_load *l, int eligible, uint64_t now, double (*read_ms)(void)) {
    if (!eligible || !l->last || now <= l->last || now - l->last >= 100000000) {
        *l = (fg_load){.last = eligible ? now : 0, .gpu_ms = -1};
        return 0;
    }
    uint64_t dt = now - l->last;
    l->last = now;
    // Never latch off on stale GPU samples. An unsuccessful trial still
    // needs two full windows of GPU pressure before suppressing another pair.
    if (l->hold && now >= l->probe) {
        *l = (fg_load){.last = now, .gpu_ms = -1};
        return 0;
    }
    l->late += dt > 35000000;
    l->span += dt;
    if (++l->n < 16) return l->hold;

    l->mean_ms = l->span / 16000000.0;
    l->gpu_ms = read_ms();
    if (!l->hold) {
        // Require active interpolation, persistent misses, <28 real fps
        // and matching GPU load. Ignore a CPU stall or a single slow frame.
        int hot = l->pairs >= 4 && l->late >= 4 && l->mean_ms >= 36.0 && l->gpu_ms >= 28.0;
        l->slow = hot ? l->slow + 1 : 0;
        if (l->slow >= 2) {
            l->hold = 1;
            l->slow = 0;
            l->probe = now + 4000000000ull;
        }
    } else {
        // Leave room for the extra pass. Two healthy windows avoid toggling
        // between modes when the cost hovers around the 33.3 ms budget.
        int cool = l->mean_ms <= 34.5 && l->gpu_ms >= 0 && l->gpu_ms <= 26.5;
        l->ready = cool ? l->ready + 1 : 0;
        if (l->ready >= 2) {
            l->hold = 0;
            l->ready = 0;
        }
    }
    l->span = 0;
    l->n = l->late = l->pairs = 0;
    return l->hold;
}
