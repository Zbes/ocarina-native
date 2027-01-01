// CPU and GPU are pipelined. Compare distributions, never add them. The pacer
// gives us a game-thread estimate (wall time less waits), and the larger of
// the replay and recorder CPU times. GPU busy time comes from completed frames.
#pragma once
#include <stdint.h>
#include <math.h>
#include <stdio.h>

#define SW_BINS 1000   // 0.25 ms bins, last reports 250 for 249.75 ms and above
#define SW_SLOW_MS 37.5
#define SW_LOAD_MS 250.0
#define SW_GPU_LAG 8

// A producer interval runs from acquire(f) to acquire(f+1). Its GPU
// timestamps arrive on a different thread, usually several frames later.
// Retain the observed interval, the pacer's game-time estimate and the
// host CPU time (the larger of the replay and recorder clocks, as the
// stage histograms take it). The recorder clock covers concurrent work
// and has no per-frame ID, so the host split is a lead, not causation:
// it exists because classifying slow intervals by game and GPU alone
// put every host-bound frame in "neither".
enum { SW_MATCH_N = 32 };
typedef struct {
    uint64_t id;
    double shown, game, host, hold;
    int valid;
} sw_interval;
typedef struct { sw_interval slot[SW_MATCH_N]; } sw_pending;
typedef struct {
    unsigned matched, slow, game, gpu, both, neither, missing;
    // The same slow intervals partitioned with the host stage counted
    // too (noh: host at or under the budget). The fields above keep
    // their game/GPU-only meaning for older logs and parsers;
    // neither_host is the residue no stage explains, and host_unknown
    // keeps a missing host reading out of it. The nine fields sum to
    // slow.
    unsigned neither_host, host_only, game_noh, gpu_noh, both_noh;
    unsigned game_host, gpu_host, all_three, host_unknown;
    // Diagnostics beside the fixed 33.3 ms classification above, which
    // cannot tell a 40 fps cap's 25 ms budget from a 30 fps cap's, and
    // counts CPU time only, so a serial game->host->GPU chain under
    // every single budget lands in neither. cap_* classifies every
    // matched interval against its own hold (the cap's
    // period at a fixed rate): cap_slow shown over 9/8 of the hold,
    // cap_neither no stage over the hold. chain_only: no stage over
    // the hold but their sum over the time shown, the serial-chain
    // signature. borrow_shadow: every stage fits the hold yet the
    // frame was shown longer, so pacing slack borrowed from the next
    // frame could in principle have covered it; borrow_ms sums the
    // excess, capped at one hold each. Log only; nothing paces by it.
    unsigned cap_slow, cap_neither, chain_only, borrow_shadow;
    double borrow_ms;
} sw_pair_counts;

static inline void sw_remember(sw_pending *p, uint64_t producer, double shown, double game, double host, double hold) {
    if (!producer) return;
    uint64_t id=producer-1;
    p->slot[id%SW_MATCH_N]=(sw_interval){id,shown,game,host,hold,1};
}

// Preserve independent stage histograms. Only compare complete observations
// with the same ID. A slow interval below both budgets may include a wait,
// pacing or preemption, and is not evidence of CPU or GPU saturation.
static inline void sw_pair(sw_pending *p, sw_pair_counts *c, uint64_t id, double gpu) {
    sw_interval *s=&p->slot[id%SW_MATCH_N];
    if (!s->valid || s->id!=id) { ++c->missing; return; }
    s->valid=0;
    if (!(gpu>0 && isfinite(gpu) && s->game>0 && isfinite(s->game) &&
          s->shown>0 && isfinite(s->shown))) { ++c->missing; return; }
    ++c->matched;
    if (s->host>0 && isfinite(s->host) && s->hold>0 && isfinite(s->hold)) {
        double hold=s->hold;
        if (s->shown>hold*9.0/8.0) ++c->cap_slow;
        int over=s->game>hold || gpu>hold || s->host>hold;
        if (!over) {
            ++c->cap_neither;
            if (s->game+s->host+gpu>s->shown) ++c->chain_only;
            if (s->shown>hold) {
                ++c->borrow_shadow;
                double excess=s->shown-hold;
                c->borrow_ms+=excess<hold ? excess : hold;
            }
        }
    }
    if (s->shown<=SW_SLOW_MS) return;
    ++c->slow;
    int g=s->game>1000.0/30, v=gpu>1000.0/30;
    if (g && v) ++c->both;
    else if (g) ++c->game;
    else if (v) ++c->gpu;
    else ++c->neither;
    if (!(s->host>0 && isfinite(s->host))) { ++c->host_unknown; return; }
    int h=s->host>1000.0/30;
    if (g && v && h) ++c->all_three;
    else if (g && h) ++c->game_host;
    else if (v && h) ++c->gpu_host;
    else if (h) ++c->host_only;
    else if (g && v) ++c->both_noh;
    else if (g) ++c->game_noh;
    else if (v) ++c->gpu_noh;
    else ++c->neither_host;
}

typedef struct {
    uint32_t n, below, hitch;
    double ms;
    uint32_t h[4][SW_BINS], valid[4], over30[3]; // game, host, GPU, hold
    double clk;
    uint32_t nclk, clk_min;
    int therm;
} sw_acc;

// The newest available timestamp used by the pacer may repeat for several
// ticks. Sample a distinct frame eight frames back, like the NVN timing log.
// No wait or late retry. Reset at scene changes and pauses.
typedef struct { uint64_t start, last; int active; } sw_cursor;
static int sw_sample_due(sw_cursor *c, uint64_t frame) {
    if (!c->active || frame < c->last) {
        *c = (sw_cursor){frame, frame, 1};
        return 0;
    }
    if (frame == c->last) return 0;
    c->last = frame;
    return frame - c->start >= SW_GPU_LAG;
}

static void sw_add(sw_acc *a, double shown, const double st[4]) {
    a->n++; a->ms += shown;
    a->below += shown > SW_SLOW_MS;
    a->hitch += shown >= SW_LOAD_MS;
    for (int k = 0; k < 4; k++) {
        double ms = st[k];
        // Zero GPU time also covers timestamp collection being unavailable.
        if (!(ms > 0.0) || !isfinite(ms)) continue;
        int b = ms >= SW_BINS / 4.0 ? SW_BINS - 1 : (int)(ms * 4);
        a->h[k][b]++;
        a->valid[k]++;
        if (k < 3 && ms > 1000.0 / 30.0) a->over30[k]++;
    }
}

static void sw_merge(sw_acc *d, const sw_acc *s) {
    d->n += s->n; d->below += s->below; d->hitch += s->hitch; d->ms += s->ms; d->clk += s->clk; d->nclk += s->nclk;
    if (s->nclk && (!d->clk_min || s->clk_min < d->clk_min)) d->clk_min = s->clk_min;
    if (s->therm > d->therm) d->therm = s->therm;
    for (int k = 0; k < 4; k++) {
        d->valid[k] += s->valid[k];
        if (k < 3) d->over30[k] += s->over30[k];
        for (int b = 0; b < SW_BINS; b++) d->h[k][b] += s->h[k][b];
    }
}

static double sw_quantile(const uint32_t *bins, int len, uint32_t n, double q) {
    if (!n) return -1;
    uint32_t want = (uint32_t)ceil(n * q), c = 0;
    if (!want) want = 1;
    for (int b = 0; b < len - 1; b++) {
        c += bins[b];
        if (c >= want) return (b + 0.5) / 4;
    }
    return len / 4.0;
}

static double sw_pct(const sw_acc *a, int k, double q) {
    return sw_quantile(a->h[k], SW_BINS, a->valid[k], q);
}

// The 30 fps reference stays fixed even when the player chooses another
// cap. A stage is flagged if >5% of its samples exceed the 33.33 ms budget.
// Unknown data never becomes a CPU diagnosis. This is a lead, not causation.
static int sw_covered(const sw_acc *a) {
    if (!a->n) return 0;
    for (int k = 0; k < 3; k++)
        if (10ull * a->valid[k] < 9ull * a->n) return 0;
    return 1;
}
static const char *sw_pressure30(const sw_acc *a) {
    static const char *const names[] = {"game", "host", "gpu"};
    if (!sw_covered(a)) return "unknown";
    int stage = -1;
    for (int k = 0; k < 3; k++) if (20ull * a->over30[k] > a->valid[k]) {
        if (stage >= 0) return "multiple";
        stage = k;
    }
    return stage < 0 ? "none" : names[stage];
}

enum { SW_FRAME_BINS = 4000 }; // frame interval up to the 1 second gap cutoff
static void sw_summary(const sw_acc *w, const uint32_t frame[SW_FRAME_BINS], char *line, size_t size) {
    snprintf(line, size,
             "stage_window frames=%u source_fps=%.2f frame_p95_ms=%.2f frame_p99_ms=%.2f hold_p50_ms=%.2f "
             "game_p95_ms=%.2f host_cpu_p95_ms=%.2f gpu_p95_ms=%.2f game_n=%u host_n=%u gpu_n=%u "
             "game_over30=%u host_over30=%u gpu_over30=%u pressure30=%s over37_5ms=%u hitches250=%u gpu_mhz=%.0f thermal_max=%d",
             w->n, w->ms > 0 ? w->n * 1000.0 / w->ms : 0.0,
             sw_quantile(frame, SW_FRAME_BINS, w->n, 0.95), sw_quantile(frame, SW_FRAME_BINS, w->n, 0.99),
             sw_pct(w, 3, 0.5), sw_pct(w, 0, 0.95), sw_pct(w, 1, 0.95), sw_pct(w, 2, 0.95),
             w->valid[0], w->valid[1], w->valid[2], w->over30[0], w->over30[1], w->over30[2], sw_pressure30(w),
             w->below, w->hitch, w->nclk ? w->clk / w->nclk : -1.0, w->therm);
}
