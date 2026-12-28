#pragma once
#include <stdint.h>

// Optional guard for a 30 fps source with motion interpolation. Observe
// real arrivals only, never the requested display grid or generated frames.
// Each sample reads existing completed GPU timestamps without a queue wait.
enum { FG_LOAD_WINDOW = 16, FG_LOAD_MEMORY_S = 90 };

// A failed probe in a busy room can be followed by a short quiet corridor.
// Keep the cost of that probe across rearming, only within this session.
typedef struct {
    uint64_t failed_at;
    double gpu_ms;
    int reported;
} fg_load_history;
typedef struct {
    uint64_t last, serial, span, shortest, longest;
    unsigned n, late, pairs, slow, ready, settle;
    int hold, bypass, helped, room_reported;
    double trial_gpu;
    fg_load_history recent;
    double mean_ms, gpu_ms, baseline_ms;
    const char *reason;
} fg_load;

// A panel where 30 fps cannot be scheduled exactly (e.g. a 50 Hz panel)
// must not trigger protection simply because the cap rounded down.
static inline int fg_load_eligible(int cap, uint64_t refresh) {
    if (cap != 30 || refresh > 17000000) return 0;
    if (!refresh) return 1; // host pacing
    uint64_t period = (33333333 + refresh / 2) / refresh * refresh;
    return period >= 32700000 && period <= 34000000;
}

// 0.8 retried every four seconds even when removing interpolation did
// nothing for the source rate. Keep generating after an unsuccessful trial
// until there is a new episode of load. Ignore the first two intervals
// across a change so draining and priming the history don't bias the test.
static inline void fg_load_resume(fg_load *l, const char *reason) {
    l->reason = reason;
    l->bypass = 1;
    l->hold = 0;
    l->ready = 0;
    l->settle = 2;
}

// Only skip a known unhelpful trial when the GPU remains below a
// 30 Hz period and the source trails it by at least 4 ms. Renewed GPU
// pressure, a materially different load, or expiry permits another probe.
static inline int fg_repeat_load(const fg_load *l, uint64_t now) {
    return l->recent.failed_at && now >= l->recent.failed_at &&
           now - l->recent.failed_at < FG_LOAD_MEMORY_S * 1000000000ull &&
           l->trial_gpu < 1000.0/30 && l->trial_gpu < l->recent.gpu_ms + 2.0 &&
           l->baseline_ms >= l->trial_gpu + 4.0;
}

static inline int fg_load_tick_mode(fg_load *l, int eligible, uint64_t serial, uint64_t now,
                                    double (*read_ms)(void), int fast) {
    l->reason = 0;
    if (!eligible || !l->last || now <= l->last) {
        int held = l->hold;
        *l = (fg_load){.last = eligible ? now : 0, .serial = serial, .gpu_ms = -1};
        if (held) l->reason = eligible ? "clock_reset" : "ineligible";
        return 0;
    }
    uint64_t dt = now - l->last;
    // A skipped source is not a slow frame. Discard partial windows, not
    // the decision to bypass this episode. Actual pauses call fg_reset.
    if (dt >= 100000000 || serial != l->serial + 1) {
        int held = l->hold;
        *l = (fg_load){.last = now, .serial = serial, .gpu_ms = -1,
                       .recent = l->recent, .bypass = l->bypass, .baseline_ms = l->baseline_ms, .mean_ms = l->mean_ms};
        if (held) fg_load_resume(l, "discontinuity");
        return 0;
    }
    l->last = now;
    l->serial = serial;
    if (l->settle) { l->settle--; l->pairs = 0; return l->hold; }
    l->late += dt > 35000000;
    if (!l->n || dt < l->shortest) l->shortest = dt;
    if (!l->n || dt > l->longest) l->longest = dt;
    l->span += dt;
    if (++l->n < FG_LOAD_WINDOW) return l->hold;

    // Use the same trimmed interval estimate on both sides. A single
    // upload stall and the fast catch-up frame do not count as a gain.
    l->mean_ms = (l->span - l->shortest - l->longest) / ((FG_LOAD_WINDOW - 2) * 1e6);
    l->gpu_ms = read_ms();
    int cool = l->mean_ms <= 34.5 && l->gpu_ms >= 0 && l->gpu_ms <= 26.5;
    if (l->bypass) {
        l->ready = cool && l->pairs >= 4 ? l->ready + 1 : 0;
        if (l->ready >= 3) {
            l->ready = 0;
            l->bypass = 0;
            l->reason = "rearmed";
        }
    } else if (!l->hold) {
        int hot = l->pairs >= 4 && l->late >= 4 && l->mean_ms >= 36.0 && l->gpu_ms >= 28.0;
        if (!hot) { l->slow = 0; l->room_reported = 0; }
        else if (!l->slow) {
            l->baseline_ms = l->mean_ms;
            l->trial_gpu = l->gpu_ms;
            l->slow = 1;
        } else {
            l->baseline_ms = (l->baseline_ms + l->mean_ms) * 0.5;
            l->trial_gpu = (l->trial_gpu + l->gpu_ms) * 0.5;
            l->slow = 0;
            if (fg_repeat_load(l, now)) {
                if (!l->recent.reported) l->reason = "repeat_load";
                l->recent.reported = 1;
            } else if (fast && l->gpu_ms < 30.0 && l->trial_gpu < 30.5 &&
                       l->baseline_ms >= l->trial_gpu + 5.0) {
                // Slow arrivals with spare GPU time. Keep generating and
                // reconsider after the next two windows, without a bypass.
                if (!l->room_reported) l->reason = "gpu_room";
                l->room_reported = 1;
            } else {
                l->room_reported = 0;
                l->recent = (fg_load_history){0};
                l->helped = 0;
                l->hold = 1;
                l->settle = 2;
                l->reason = "trial";
            }
        }
    } else {
        // Completed GPU timestamps lag arrivals. Judge the benefit by
        // source cadence, and use GPU time only to detect spare capacity.
        if (l->mean_ms > 35.0 || l->baseline_ms - l->mean_ms < 2.0) {
            // Never learn from missing readings, or penalize an earlier
            // gain when the workload changes later in a successful hold.
            if (!l->helped && l->gpu_ms >= 0 && l->baseline_ms - l->mean_ms < 2.0)
                l->recent = (fg_load_history){.failed_at=now, .gpu_ms=l->trial_gpu};
            fg_load_resume(l, "no_gain");
        } else if (!(l->gpu_ms >= 0))
            fg_load_resume(l, "no_sample");
        else {
            l->helped = 1;
            // For a small gain with margin on both clocks, two good
            // windows suffice. Preserve long holds that saved substantial
            // source time or started with a saturated GPU.
            int recovered = fast && l->trial_gpu < 32.0 && l->mean_ms <= 34.5 &&
                            l->gpu_ms <= 29.5 && l->baseline_ms - l->mean_ms <= 4.0;
            l->ready = (cool || recovered) ? l->ready + 1 : 0;
            if (l->ready >= 2) fg_load_resume(l, cool ? "headroom" : "gpu_recovered");
        }
    }
    l->span = 0;
    l->n = l->late = l->pairs = 0;
    return l->hold;
}

static inline int fg_load_tick(fg_load *l, int eligible, uint64_t serial, uint64_t now, double (*read_ms)(void)) {
    return fg_load_tick_mode(l, eligible, serial, now, read_ms, 1);
}
