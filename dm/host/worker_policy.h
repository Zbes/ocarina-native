// CPU deltas belong to one live guest, over a whole present window. A
// sender can finish a long wait by forwarding a GPU signal without doing
// much CPU work. Its elapsed wake time on its own never qualifies it.
#pragma once
#include <stdint.h>
enum { GW_FRAMES = 150 };
typedef struct {
    uint64_t id, cpu_ns, wake_ns, wakes;
} gw_cost;
typedef struct {
    uint64_t last;
    unsigned streak, reference, trial, cooldown;
} gw_policy;

static inline uint64_t gw_delta(uint64_t previous, uint64_t now, uint64_t frames, uint64_t wall) {
    if (!previous || now <= previous || frames != GW_FRAMES || !wall || now - previous > wall + 1000000) return 0;
    return now - previous;
}

static inline int gw_eligible(gw_cost c, unsigned frames) {
    // One ms of excess wake time and 6 ms CPU per frame. Ignore a one-off
    // upload or loading screen even if it dominates the wake ranking.
    return frames && c.id && c.wakes >= 12 && c.wake_ns >= UINT64_C(1000000)*frames &&
        c.cpu_ns >= UINT64_C(6000000)*frames;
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
            !(gpu_ms > 0 && gpu_ms < 31.5) || !gw_eligible(c, GW_FRAMES)) {
        *p = (gw_policy){0};
        return 0;
    }
    if (p->last != c.id) {
        *p = (gw_policy){.last = c.id, .streak = 1, .reference = slow};
        return 0;
    }
    if (p->streak == 1) { p->reference += slow; p->streak = 2; }
    else {
        // Compare pairs of windows. Stop spending power if the frequency
        // of slow frames hasn't fallen, and leave six windows to cool.
        p->trial += slow;
        if (++p->streak == 4) {
            if (p->trial >= p->reference) {
                *p = (gw_policy){.cooldown = 6};
                return 0;
            }
            p->streak = 2;
            p->trial = 0;
        }
    }
    return p->last;
}
