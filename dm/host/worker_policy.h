// CPU deltas belong to one live guest, over a whole present window. A
// sender can finish a long wait by forwarding a GPU signal without doing
// much CPU work. Its elapsed wake time on its own never qualifies it.
#pragma once
#include <stdint.h>
enum { GW_FRAMES = 150, GW_TRIAL_PAIRS = 3 };
typedef struct {
    uint64_t id, cpu_ns, wake_ns, wakes;
} gw_cost;
typedef struct {
    uint64_t last;
    unsigned streak, reference, trial, cooldown, bridged, pairs;
} gw_policy;

static inline uint64_t gw_delta(uint64_t previous, uint64_t now, uint64_t frames, uint64_t wall) {
    if (!previous || now <= previous || frames != GW_FRAMES || !wall || now - previous > wall + 1000000) return 0;
    return now - previous;
}

static inline int gw_eligible(gw_cost c, unsigned frames) {
    // Count CPU time separately from the excess wait charged to a sender.
    // A recurrent 2-4 ms worker can delay the main thread even when no
    // individual worker spends 6 ms per frame on the CPU.
    return frames && c.id && c.wakes >= 12 && c.wake_ns >= UINT64_C(1000000)*frames &&
        c.cpu_ns >= UINT64_C(2000000)*frames;
}

static inline int gw_recurrent(unsigned late, unsigned slow) {
    // Count a sender at most once per late frame. A high wake count
    // during loading or unrelated late frames must not trigger a trial.
    return late >= 3 && late * 4 >= slow;
}

// A signal may finish a wait that began during a loading stall. If the
// attributed excess alone averages more than a whole 30 Hz frame on the
// late samples, do not use that sender for an affinity decision. Keep the
// original timing in the diagnostics.
static inline int gw_stalled(unsigned late, uint64_t late_ns) {
    return late && late_ns > UINT64_C(33333334) * late;
}

// For ranking only: combine the observed late-frame burden with what we
// would expect on that many frames at the sender's window average. An
// often-used signal on *healthy* frames must not crowd out a worker that
// repeatedly delays late ones. Eligibility still uses unweighted totals.
static inline gw_cost gw_rank(gw_cost c, unsigned slow, uint64_t late_ns) {
    c.wake_ns = late_ns + (c.wake_ns / GW_FRAMES) * slow;
    return c;
}

static inline int gw_prefer(gw_cost c, gw_cost best, uint64_t last) {
    // When two workers alternate as the top sender, keep measuring the
    // previous one while its attributed delay stays within 20% of the max.
    // Compare without multiplying the (potentially large) raw nanoseconds.
    if (!best.id) return 1;
    if (c.id == last) return c.wake_ns >= best.wake_ns - best.wake_ns / 5;
    if (best.id == last) return best.wake_ns < c.wake_ns - c.wake_ns / 5;
    return c.wake_ns > best.wake_ns || (c.wake_ns == best.wake_ns && c.id < best.id);
}

// Both contenders must independently qualify *this* window. Keep the
// incumbent for one close reversal beyond the ordinary 20% tie band only
// when it also accounts for comparable excess on late frames. A sustained
// lead switches candidates normally. Never carry an absent worker forward.
static inline int gw_bridge(const gw_policy *p, gw_cost incumbent, gw_cost leader,
                            uint64_t old_late_ns, uint64_t new_late_ns) {
    if (!incumbent.id || incumbent.id != p->last || !leader.id ||
        incumbent.id == leader.id || p->bridged || !old_late_ns || !new_late_ns) return 0;
    return incumbent.wake_ns >= leader.wake_ns - leader.wake_ns / 3 &&
           old_late_ns >= new_late_ns - new_late_ns / 3;
}

static inline uint64_t gw_pick(gw_policy *p, gw_cost c, int allowed, int cap,
        unsigned good, unsigned slow, int thermal, float heat, double gpu_ms) {
    // Require two complete, comparable windows with steady pressure before
    // expanding ONE thread's allowed set. Missing CPU/GPU/status data,
    // switching caps and thermal pressure all return to the normal set.
    if (p->cooldown) { --p->cooldown; return 0; }
    // Some devices expose only Android status. Require nominal in that case.
    int cool = (thermal == 0 && heat == -1.f) ||
               (thermal >= 0 && thermal <= 1 && heat >= 0.f && heat < 0.85f);
    if (!allowed || cap != 30 || good < GW_FRAMES-3 || slow < 6 || !cool ||
            !(gpu_ms > 0 && gpu_ms < 30.0) || !gw_eligible(c, GW_FRAMES)) {
        *p = (gw_policy){0};
        return 0;
    }
    if (p->last != c.id) {
        *p = (gw_policy){.last = c.id, .streak = 1, .reference = slow};
        return 0;
    }
    if (p->streak == 1) { p->reference += slow; p->streak = 2; }
    else {
        // Compare pairs of windows. Require at least 10% fewer late frames
        // to keep the extra CPUs, or leave six windows to cool.
        p->trial += slow;
        if (++p->streak == 4) {
            if (p->trial * 10 > p->reference * 9) {
                *p = (gw_policy){.cooldown = 6};
                return 0;
            }
            // A reference taken in a loading burst can make every later
            // scene look faster. After three passing pairs (~30 s), restore
            // the original mask for two fresh control windows.
            if (++p->pairs == GW_TRIAL_PAIRS) {
                *p = (gw_policy){0};
                return 0;
            }
            p->streak = 2;
            p->trial = 0;
        }
    }
    return p->last;
}
