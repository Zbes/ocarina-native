// CPU deltas belong to one live guest, over a whole present window. A
// sender can finish a long wait by forwarding a GPU signal without doing
// much CPU work. Its elapsed wake time on its own never qualifies it.
#pragma once
#include <stdint.h>
enum { GW_FRAMES = 150, GW_STEP = 30, GW_TRIAL_PAIRS = 3, GW_COOLDOWN = 6 * GW_FRAMES / GW_STEP };
_Static_assert(GW_FRAMES % GW_STEP == 0, "whole worker samples per diagnostic window");
typedef struct {
    uint64_t id, cpu_ns, wake_ns, wakes;
} gw_cost;
typedef struct {
    uint64_t last;
    unsigned streak, reference, trial, cooldown, bridged, pairs;
} gw_policy;

static inline uint64_t gw_delta(uint64_t previous, uint64_t now, uint64_t frames, uint64_t wall) {
    if (!previous || now <= previous || (frames != GW_FRAMES && frames != GW_STEP) ||
        !wall || now - previous > wall + 1000000) return 0;
    return now - previous;
}

// Sample the sender only while the main thread is waiting for its
// signal. Work done elsewhere in the frame cannot qualify a relay.
static inline int gw_overlap(uint64_t wall, uint64_t before, uint64_t after) {
    if (!before || after <= before || wall <= 2000000 || wall > 33333334) return 0;
    uint64_t cpu = after - before;
    // A 1 ms CPU burst still matters in a long wait that also contains
    // device work. Keep a proportional floor and reject loading stalls.
    return cpu <= wall + 100000 && cpu >= 500000 &&
        (cpu >= wall / 5 || (cpu >= 1000000 && cpu >= wall / 10));
}

static inline int gw_covered(uint64_t wakes, unsigned checked) {
    // Unknown samples are not inactive samples. Require real coverage
    // and tolerate a signal racing the presenter's snapshot boundary.
    return wakes && checked && checked <= wakes+1 && (uint64_t)checked * 4 >= wakes;
}
static inline int gw_supported(uint64_t wakes, unsigned checked, unsigned active, uint64_t cpu_us) {
    if (!gw_covered(wakes,checked) || active > checked) return 0;
    // A worker can signal many unrelated fences. Require repeated,
    // substantial work instead of CPU overlap on half of all signals.
    // With one extra snapshot, discount a whole burst and require that
    // the remaining bursts alone establish at least 2 ms (4 x 0.5 ms).
    if (checked > wakes) return active >= 5 && (active-1)*8 >= checked-1;
    return active >= 2 && active*8 >= checked && cpu_us >= 2000;
}

// A job worker can service many cheap relays between expensive CPU jobs.
// A low active/checked fraction alone need not hide multiple CPU-dominant
// signals. Reject slow storage, scheduler, sleep and partial-clock samples.
static inline int gw_strong(uint64_t wall, uint64_t cpu, uint64_t blocked) {
    return wall>2000000 && wall<=33333334 && cpu<=wall+100000 &&
        cpu>=1500000 && cpu>=wall/3 && blocked<=wall/4;
}
static inline int gw_bursts(uint64_t wakes, unsigned checked, unsigned active,
                            uint64_t cpu_us, unsigned strong) {
    return gw_covered(wakes,checked) && checked<=wakes && active<=checked &&
        strong<=active && strong>=3 && cpu_us>=6000;
}

static inline int gw_eligible(gw_cost c, unsigned frames) {
    // Count CPU time separately from the excess wait charged to a sender.
    // A recurrent 2-4 ms worker can delay the main thread even when no
    // individual worker spends 6 ms per frame on the CPU.
    return frames && c.id && c.wakes >= (12*frames + GW_FRAMES-1)/GW_FRAMES &&
        c.wake_ns >= UINT64_C(1000000)*frames &&
        c.cpu_ns >= UINT64_C(2000000)*frames;
}

static inline int gw_recurrent(unsigned late, unsigned slow) {
    // Count a sender at most once per late frame. A high wake count
    // during loading or unrelated late frames must not trigger a trial.
    return late >= 2 && late * 4 >= slow;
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
    c.wake_ns = late_ns + (c.wake_ns / GW_STEP) * slow;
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

// The extra-core trial runs at the 30 and 40 caps. At 40 the serial
// replay/latch/GPU chain slips a third of frames one refresh (33.3 ms
// against a 25 ms hold); the trial, its pair comparison, cooldown and
// thermal gates are the same evidence either cap demands.
static inline int gw_cap_allowed(int cap) { return cap == 30 || cap == 40; }

static inline int gw_cool(int thermal, float heat) {
    // Some devices expose only Android status. Require nominal in that case.
    return (thermal == 0 && heat == -1.f) ||
           (thermal >= 0 && thermal <= 1 && heat >= 0.f && heat < 0.85f);
}
static inline int gw_safe(int thermal, float heat, double gpu_ms) {
    return gw_cool(thermal,heat) && gpu_ms > 0 && gpu_ms < 30.0;
}

static inline uint64_t gw_pick(gw_policy *p, gw_cost c, int allowed, int cap,
        unsigned good, unsigned slow, int thermal, float heat, double gpu_ms) {
    // Require two complete, comparable windows with steady pressure before
    // expanding ONE thread's allowed set. Missing CPU/GPU/status data,
    // switching caps and thermal pressure all return to the normal set.
    if (p->cooldown) { --p->cooldown; return 0; }
    // Stop a clear regression after one sample, even if a new sender
    // has taken the lead. A small fluctuation gets the full trial.
    if (p->streak >= 2 && good >= GW_STEP-1 && 2 * slow > p->reference + 4) {
        *p = (gw_policy){.cooldown = GW_COOLDOWN};
        return 0;
    }
    if (!allowed || !gw_cap_allowed(cap) || good < GW_STEP-1 || good > GW_STEP || slow < 3 ||
            !gw_safe(thermal, heat, gpu_ms) || !gw_eligible(c, GW_STEP)) {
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
        // to keep the extra CPUs. Retain the original 30-second cooldown.
        p->trial += slow;
        if (++p->streak == 4) {
            if (p->trial * 10 > p->reference * 9) {
                *p = (gw_policy){.cooldown = GW_COOLDOWN};
                return 0;
            }
            // A reference taken in a loading burst can make every later
            // scene look faster. After three passing pairs (~6 s), restore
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
