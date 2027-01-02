// The serial chain's window (1.9.9): what the pace sleep, the wake and
// the publish look like over 300 presents, logged only. The 1.9.8 logs
// showed every stage fitting the hold while the shown interval slipped
// a refresh (stage_window's borrow_shadow), so the missing numbers are
// the sleep that could be borrowed from, how deep the queue already is
// when the replay wakes, how long wake-to-publish takes, and how much
// margin the publish leaves before show_at. Bins are 0.25 ms; the
// ready margin is signed (negative: published after show_at).
#pragma once
#include <stdint.h>
#include <string.h>

// Why a pace sleep was or was not shortened (pace_borrow.h, front).
enum {
    CW_BORROWED,       // the generalised borrow shortened this sleep
    CW_WHY_PREROLL,    // the frame-generation preroll shortened it
    CW_WHY_OFF,        // DM_VK_PACE_BORROW=0 (or DM_VK_SAFE)
    CW_WHY_NO_LEASE,   // no late-original pattern, so no lease
    CW_WHY_BACKOFF,    // a trial scored badly; cooling down
    CW_WHY_GUARDED,    // guarded/tight/spacing, side menu, background
    CW_WHY_SLEEP,      // the sleep itself was 2 ms or less
    CW_WHY_PERIOD,     // period/refresh outside the borrowable range
    CW_WHY_STALE,      // the lease or the display reports went stale
    CW_WHY_N
};

enum { CW_FRAMES = 300, CW_BINS = 320 };   // 0.25 ms bins to 80 ms
typedef struct {
    unsigned n;                            // pace sleeps in the window
    uint32_t sleep_h[CW_BINS], sleep_n, sleep_ge2;
    uint32_t wake_h[CW_BINS], wake_n;      // wake -> next publish
    uint32_t margin_h[CW_BINS], margin_n, margin_late;  // show_at - publish, +40 ms offset
    unsigned queue_n, queue_max;
    uint64_t queue_sum;
    unsigned why[CW_WHY_N];
    // Mapped-park position, differenced from the replay worker's
    // cumulative totals (nvn_queue.inc dm_mapped_park_totals) at the
    // window's first and last sleep: parks, their start offset from
    // the frame boundary (the pace sleep's end) and their duration.
    uint64_t mapped_parks0, mapped_at0, mapped_ns0;
    int mapped_seen;
} cw_acc;

static inline void cw_bin(uint32_t *h, uint64_t ns) {
    uint64_t b = ns / 250000;
    h[b < CW_BINS ? b : CW_BINS - 1]++;
}
static inline void cw_add_sleep(cw_acc *a, uint64_t ns, int why) {
    ++a->n;
    cw_bin(a->sleep_h, ns); ++a->sleep_n;
    a->sleep_ge2 += ns >= 2000000;
    if (why >= 0 && why < CW_WHY_N) ++a->why[why];
}
static inline void cw_add_queue(cw_acc *a, unsigned depth) {
    ++a->queue_n; a->queue_sum += depth;
    if (depth > a->queue_max) a->queue_max = depth;
}
static inline void cw_add_wake_publish(cw_acc *a, uint64_t ns) {
    if (ns > 200000000ull) return;   // a pause, not the chain
    cw_bin(a->wake_h, ns); ++a->wake_n;
}
static inline void cw_add_margin(cw_acc *a, int64_t ns) {
    if (ns > 100000000 || ns < -100000000) return;
    int64_t shifted = ns + 40000000;   // -40 ms .. +40 ms into the bins
    uint64_t b = shifted <= 0 ? 0 : (uint64_t)shifted / 250000;
    a->margin_h[b < CW_BINS ? b : CW_BINS - 1]++;
    ++a->margin_n;
    a->margin_late += ns < 0;
}
// Quantile in ms; margin bins carry the +40 ms offset back out.
static inline double cw_quantile(const uint32_t *h, unsigned n, double q, double offset_ms) {
    if (!n) return -1.0;
    unsigned want = (unsigned)(n * q + 0.999999);
    if (!want) want = 1;
    if (want > n) want = n;
    unsigned c = 0;
    for (int b = 0; b < CW_BINS; b++) {
        c += h[b];
        if (c >= want) return (b + 0.5) * 0.25 - offset_ms;
    }
    return CW_BINS * 0.25 - offset_ms;
}
static inline int cw_full(const cw_acc *a) { return a->n >= CW_FRAMES; }
static inline void cw_reset(cw_acc *a) {
    uint64_t p = a->mapped_parks0, at = a->mapped_at0, ns = a->mapped_ns0;
    int seen = a->mapped_seen;
    memset(a, 0, sizeof *a);
    a->mapped_parks0 = p; a->mapped_at0 = at; a->mapped_ns0 = ns;
    a->mapped_seen = seen;
}
