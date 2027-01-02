#pragma once
#include <stdint.h>

// Optional guard for a 30 fps source with motion interpolation. Observe
// real arrivals only, never the requested display grid or generated frames.
// Each sample reads existing completed GPU timestamps without a queue wait.
enum { FG_LOAD_WINDOW = 16, FG_LOAD_MEMORY_S = 90, FG_HOLD_CAP = 20 };   // hold windows at most (1.9.8, below)

// A failed probe in a busy room can be followed by a short quiet corridor.
// Keep the cost of that probe across rearming, only within this session.
typedef struct {
    uint64_t failed_at;
    double gpu_ms, source_ms;
    int reported;
} fg_load_history;
typedef struct {
    uint64_t last, serial, span, shortest, longest;
    unsigned n, late, pairs, slow, ready, settle, near_windows;
    int hold, bypass, helped, room_reported;
    double trial_gpu;
    fg_load_history recent;
    double mean_ms, gpu_ms, baseline_ms;
    uint64_t gpu_tag[FG_LOAD_WINDOW];
    unsigned gpu_samples, gpu_over30, source_over24, relief_windows;
    unsigned hold_windows, holds, resumes, caps;   // this hold's windows; probes, resumes and cap resumes so far (the log's counters)
    int no_relax;   // DM_VK_FG_HOLD_RELAX=0: the recovery test and hold length as before 1.9.8 (front_android.c sets it each frame)
    const char *reason;
} fg_load;

// Read only completed replay work from this exact block of source arrivals.
// HUD averages reach back across a mode transition. Recorder frame numbers
// need not equal present serials, so use the tag published with each image.
// Exclude the open tail and reject ambiguous tags. Never wait for a result.
static inline double fg_load_completed(fg_load *l, double (*read_tag)(uint64_t)) {
    l->gpu_samples=l->gpu_over30=0;
    for (unsigned i=1; i<FG_LOAD_WINDOW; ++i)
        if (l->gpu_tag[i] <= l->gpu_tag[i-1]) return -1;
    double total=0;
    for (unsigned i=0; i<FG_LOAD_WINDOW-1; ++i) {
        double ms=read_tag(l->gpu_tag[i]);
        if (ms>=0) {
            total+=ms;
            ++l->gpu_samples;
            l->gpu_over30+=ms>1000.0/30;
        }
    }
    return l->gpu_samples>=FG_LOAD_WINDOW/2 ? total/l->gpu_samples : -1;
}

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
    if (l->hold) l->resumes++;
    l->bypass = 1;
    l->hold = 0;
    l->ready = 0;
    l->settle = 2;
}

// Skip a known unhelpful trial when the GPU remains below a
// 30 Hz period and the source trails it by at least 4 ms. Renewed GPU
// pressure, a materially different load, or expiry permits another probe.
static inline int fg_repeat_load(const fg_load *l, uint64_t now) {
    return l->recent.failed_at && now >= l->recent.failed_at &&
           now - l->recent.failed_at < FG_LOAD_MEMORY_S * 1000000000ull &&
           l->trial_gpu < 1000.0/30 && l->trial_gpu < l->recent.gpu_ms + 2.0 &&
           l->baseline_ms >= l->trial_gpu + 4.0;
}

// A short CPU/GPU gap is not by itself a reason to keep retrying a
// failed trial in the same scene. Remember a similar GPU load even when
// the display is saturated. A new, substantially higher source cost, an
// extra 1.5 ms of GPU work or expiry can still trigger another test.
static inline int fg_similar_failure(const fg_load *l, uint64_t now) {
    double delta = l->baseline_ms - l->recent.source_ms;
    return l->recent.failed_at && now >= l->recent.failed_at &&
           now - l->recent.failed_at < FG_LOAD_MEMORY_S * 1000000000ull &&
           delta >= -1.5 && delta <= 1.5 &&
           l->trial_gpu >= l->recent.gpu_ms - 1.5 &&
           l->trial_gpu < l->recent.gpu_ms + 1.5;
}

static inline void fg_start_probe(fg_load *l, const char *reason) {
    l->slow = l->ready = l->near_windows = l->relief_windows = 0;
    l->bypass = l->room_reported = l->helped = 0;
    l->recent = (fg_load_history){0};
    l->hold = 1;
    l->holds++;
    l->hold_windows = 0;
    l->settle = 2;
    l->reason = reason;
}

// A gain from 41 ms to 35.6 ms is meaningful even though the source
// still missed 35 ms. Require GPU relief too, and never let that near
// miss alone justify an unlimited original-only run. A source reaching
// 35 ms goes through the normal sustained-gain and recovery tests.
static inline int fg_near_gain(const fg_load *l) {
    return !l->helped && l->mean_ms > 35.0 && l->mean_ms <= 36.5 &&
           l->baseline_ms - l->mean_ms >= 4.0 && l->trial_gpu >= 30.5 &&
           l->gpu_ms > 0 && l->trial_gpu - l->gpu_ms >= 2.0;
}

// At 19-23 source FPS, a second full baseline window can take another
// 700-850 ms. A single upload spike must not trigger this path. Require
// frequent misses on both clocks, real generated pairs and completed
// frame-local GPU timestamps. Preserve the normal retry and cooldown rules.
static inline int fg_severe_load(const fg_load *l) {
    return l->mean_ms>=44.0 && l->source_over24>=FG_LOAD_WINDOW/2 &&
           l->gpu_ms>=36.5 && l->gpu_samples>=FG_LOAD_WINDOW/2 &&
           l->gpu_over30*2>l->gpu_samples;
}

// A large improvement can still miss the 35 ms recovery target in a
// loaded scene. Permit at most two extra measurement windows, never a
// permanent original-only mode on the strength of a partial recovery.
static inline int fg_partial_relief(const fg_load *l) {
    return !l->helped && !l->near_windows && l->mean_ms>36.5 &&
           l->baseline_ms>=44.0 && l->baseline_ms-l->mean_ms>=6.0 &&
           l->trial_gpu>=36.5 && l->gpu_ms>0 && l->trial_gpu-l->gpu_ms>=3.0;
}

static inline int fg_load_tick_source(fg_load *l, int eligible, uint64_t serial, uint64_t now,
                                      uint64_t tag, double (*read_tag)(uint64_t),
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
    if (!l->n) l->source_over24=0;
    l->source_over24+=dt>41666667;
    l->late += dt > 35000000;
    if (!l->n || dt < l->shortest) l->shortest = dt;
    if (!l->n || dt > l->longest) l->longest = dt;
    l->span += dt;
    // n restarts on a reset, a skipped source and every mode decision.
    // Only accepted (post-settle) intervals fill the block.
    l->gpu_tag[l->n]=tag;
    if (++l->n < FG_LOAD_WINDOW) return l->hold;

    // Use the same trimmed interval estimate on both sides. A single
    // upload stall and the fast catch-up frame do not count as a gain.
    l->mean_ms = (l->span - l->shortest - l->longest) / ((FG_LOAD_WINDOW - 2) * 1e6);
    l->gpu_ms = read_tag ? fg_load_completed(l,read_tag) : read_ms();
    int cool = l->mean_ms <= 34.5 && l->gpu_ms >= 0 && l->gpu_ms <= 26.5;
    int hot = l->pairs >= 4 && l->late >= 4 && l->mean_ms >= 36.0 && l->gpu_ms >= 28.0;
    if (l->bypass) {
        // No-gain bypass formerly required an easy scene to end. If GPU
        // demand grows well beyond the failed probe, allow a fresh trial
        // after two *consecutive* saturated windows. Requiring a further
        // rise each time rules out an on/off loop at constant demand.
        int stronger = fast && hot && l->recent.failed_at && l->gpu_ms >= 34.5 &&
                       l->gpu_ms >= l->recent.gpu_ms + 2.0;
        if (!stronger) l->slow = 0;
        else if (!l->slow) {
            l->baseline_ms = l->mean_ms;
            l->trial_gpu = l->gpu_ms;
            l->slow = 1;
        } else {
            l->baseline_ms = (l->baseline_ms + l->mean_ms) * 0.5;
            l->trial_gpu = (l->trial_gpu + l->gpu_ms) * 0.5;
            fg_start_probe(l, "gpu_retry");
        }
        l->ready = cool && l->pairs >= 4 ? l->ready + 1 : 0;
        if (l->ready >= 3) {
            l->ready = 0;
            l->bypass = 0;
            l->near_windows = l->relief_windows = 0;
            l->reason = "rearmed";
        }
    } else if (!l->hold) {
        if (!hot) { l->slow = 0; l->room_reported = 0; }
        else if (!l->slow) {
            l->baseline_ms = l->mean_ms;
            l->trial_gpu = l->gpu_ms;
            l->slow = 1;
            if (fast && read_tag && fg_severe_load(l) && !fg_similar_failure(l,now))
                fg_start_probe(l, "overload");
        } else {
            l->baseline_ms = (l->baseline_ms + l->mean_ms) * 0.5;
            l->trial_gpu = (l->trial_gpu + l->gpu_ms) * 0.5;
            l->slow = 0;
            if (fg_repeat_load(l, now) || (fast && fg_similar_failure(l, now))) {
                if (!l->recent.reported) l->reason = "repeat_load";
                l->recent.reported = 1;
            } else if (fast && l->gpu_ms < 30.0 &&
                       ((l->trial_gpu < 30.5 && l->baseline_ms >= l->trial_gpu + 5.0) ||
                        (l->trial_gpu >= l->gpu_ms + 1.0 && l->mean_ms >= l->gpu_ms + 5.0))) {
                // Slow arrivals with spare GPU time. Keep generating and
                // reconsider after the next two windows, without a bypass.
                if (!l->room_reported) l->reason = "gpu_room";
                l->room_reported = 1;
            } else {
                fg_start_probe(l, "trial");
            }
        }
    } else {
        l->hold_windows++;
        // Completed GPU timestamps lag arrivals. Judge a full recovery by
        // source cadence. Confirm a partial recovery with GPU relief.
        if (fast && read_tag && fg_partial_relief(l)) {
            if (l->relief_windows>=2) fg_load_resume(l,"relief_limit");
            else { ++l->relief_windows; l->reason="relief"; }
        } else if (fast && fg_near_gain(l)) {
            ++l->near_windows;
            if (l->near_windows >= 3) fg_load_resume(l, "near_limit");
            else l->reason = l->near_windows == 1 ? "near_check" : "near_gain";
        } else if (l->mean_ms > 35.0 || l->baseline_ms - l->mean_ms < 2.0) {
            // Never learn from missing readings, or penalize an earlier
            // gain when the workload changes later in a successful hold.
            if (!l->helped && !l->near_windows && !l->relief_windows &&
                l->gpu_ms >= 0 && l->baseline_ms - l->mean_ms < 2.0)
                l->recent = (fg_load_history){.failed_at=now, .gpu_ms=l->trial_gpu, .source_ms=l->baseline_ms};
            fg_load_resume(l, "no_gain");
        } else if (!(l->gpu_ms >= 0))
            fg_load_resume(l, "no_sample");
        else {
            l->helped = 1;
            // Two good windows resume. Before 1.9.8 a hold that saved
            // substantial source time, or started with a saturated GPU,
            // was preserved until the stricter cool test passed: on the
            // Y700 (2027-01-02) the source recovered and generation stayed
            // off for 10-15 s with nothing logged. A recovered source
            // with the GPU under 31 ms is enough now; the bypass still
            // keeps a fresh probe from following at once.
            int recovered = fast && l->mean_ms <= 34.5 && l->gpu_ms >= 0 &&
                            (l->no_relax ? l->trial_gpu < 32.0 && l->gpu_ms <= 29.5 &&
                                           l->baseline_ms - l->mean_ms <= 4.0
                                         : l->gpu_ms <= 31.0);
            l->ready = (cool || recovered) ? l->ready + 1 : 0;
            if (l->ready >= 2) fg_load_resume(l, cool ? "headroom" : "gpu_recovered");
        }
        // No hold runs on without a bound or a word: at the cap
        // generation resumes whatever the clocks say (the bypass
        // governs any fresh probe), and a long hold says so as it goes.
        if (l->hold && !l->no_relax && l->hold_windows >= FG_HOLD_CAP) {
            l->caps++;
            fg_load_resume(l, "hold_cap");
        } else if (l->hold && !l->reason && l->hold_windows % 8 == 0)
            l->reason = "hold_wait";
    }
    l->span = 0;
    l->n = l->late = l->pairs = 0;
    return l->hold;
}

static inline int fg_load_tick_mode(fg_load *l, int eligible, uint64_t serial, uint64_t now,
                                    double (*read_ms)(void), int fast) {
    return fg_load_tick_source(l,eligible,serial,now,0,0,read_ms,fast);
}
static inline int fg_load_tick(fg_load *l, int eligible, uint64_t serial, uint64_t now, double (*read_ms)(void)) {
    return fg_load_tick_mode(l, eligible, serial, now, read_ms, 1);
}
