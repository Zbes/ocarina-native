// Generalised pace-slack borrowing (1.9.9). The frame-generation
// preroll (fg_present.h) already borrows up to 3 ms from the replay's
// pacing sleep, but only inside a four-refresh pair whose midpoint
// latched 3/1 twice. The 1.9.8 logs showed the same one-refresh slip
// with generation off and at odd holds, where no preroll can fire:
// every stage fits the hold, the serial chain crosses the latch, and
// the pace sleep still holds 15-17 ms of slack. This tracker widens
// the lease to the pattern itself -- originals shown a refresh late --
// whatever presents them (solo, a pair's original, an odd hold's
// original). Since 1.9.11 one late original earns the trial: in the
// 1.9.10 Y700 log ready_late ran about 6 % of presents with the sleep
// at a 17 ms median, so two lates in four rarely lined up
// (why_no_lease was 3,521 of 5,700 chain sleeps) while each single
// slip was the visible judder and the chain's phase stayed latched
// late behind it. The trial is scored as before and backs off on
// crowding, so a lone hitch costs at most a few borrowed sleeps;
// DM_VK_PACE_BORROW_LEASE=4 (or 3) restores the two-late pattern.
//
// The borrow is a replay wake, not a presentation-time offset: the
// nominal grid, show_at and the next period are untouched, so input
// latency is unchanged by construction; only work starts earlier
// inside a sleep that already existed. It never spins, never borrows
// from a sleep of 2 ms or less, keeps 0.5 ms of idle, and caps at
// 3 ms (DM_VK_PACE_BORROW_MS can only lower it). A trial is scored on
// the borrowed originals' gaps: evenness that worsens (short gaps, or
// few nominal gaps) backs off for 2 s, as the preroll's scoring does.
// Guarded/tight/spacing states lend nothing (the caller passes
// allowed=0), but since 1.9.12 they no longer kill the trial, and a
// trial that expires with no bad evidence renews instead of backing
// off: in the 1.9.11 logs borrowed gaps scored 97-100 % good, yet in
// the heavy stretch the sleep stayed at or under 2 ms, so no
// borrowed original ever arrived, the 900 ms trial expired into a
// 2 s backoff (one session: 50 trials, all backoff), and the borrow
// was blocked exactly when the sleep came back. Backoff is now only
// for scored crowding, as the scoring below already decides.
// DM_VK_PACE_BORROW_BACKOFF=1 restores the expiry backoff and the
// guarded stop. DM_VK_PACE_BORROW=0 turns it off.
#pragma once
#include <stdint.h>
#include "chain_window.h"
#include "fg_present.h"

// How an original was presented, for scoring.
enum { PB_PLAIN, PB_BORROWED, PB_OTHER };   // OTHER: the preroll borrowed it

typedef struct {
    uint64_t start;        // trial start (actual scanout), 0 = no trial
    uint64_t backoff_until;
    uint64_t latest;       // newest original's actual scanout
    uint64_t prev_actual, prev_target;
    unsigned outcomes;     // last originals' lateness, newest in bit 0
    unsigned seen, good, short_gap;   // this trial's borrowed scoring
    unsigned trials, used, seen_total, good_total, backoffs;
    int lease_span;        // 0 or 1: one late earns a trial (1.9.11); 3 or 4: two lates in that span (DM_VK_PACE_BORROW_LEASE)
    int legacy_backoff;    // DM_VK_PACE_BORROW_BACKOFF=1: expiry backs off and guarded stops the trial, as before 1.9.12
    unsigned renewals;     // trials renewed on expiry with no bad evidence (1.9.12, for the log)
} pb_tracker;

static inline void pb_stop(pb_tracker *t) {
    t->start = 0;
    t->seen = t->good = t->short_gap = 0;
    t->outcomes = 0;
}
static inline void pb_backoff(pb_tracker *t, uint64_t at) {
    ++t->backoffs;
    pb_stop(t);
    t->backoff_until = at + 2000000000ull;
}

// One original's display report. target is its nominal show_at (half a
// refresh before the latch it aimed at); late is a latch a refresh or
// more past that, the same test fg_track_report counts. allowed is
// the caller's guard state at report time.
static inline void pb_observe(pb_tracker *t, uint64_t target, uint64_t actual,
                              uint64_t refresh, int how, int allowed) {
    if (!target || !actual || !fg_four_period(refresh)) return;
    if (t->latest && actual <= t->latest) return;   // out of order: no pattern
    int late = actual > target + refresh;
    // The gap against the previous original, in refreshes, beside the
    // nominal one their targets promise. A borrowed original is good
    // when it keeps the nominal gap, short when it crowds its
    // predecessor (the evenness the borrow must not break).
    int gap_known = 0, gap_good = 0, gap_short = 0;
    if (t->prev_actual && t->prev_target && target > t->prev_target &&
        actual > t->prev_actual) {
        uint64_t want = (target - t->prev_target + refresh / 2) / refresh;
        uint64_t got = (actual - t->prev_actual + refresh / 2) / refresh;
        if (want >= 2 && want <= 7) {
            gap_known = 1;
            gap_good = got == want;
            gap_short = got < want;
        }
    }
    t->prev_actual = actual;
    t->prev_target = target;
    t->latest = actual;
    if (how == PB_OTHER) return;   // the preroll's frame: neither scored nor pattern
    if (!allowed) { if (t->legacy_backoff) pb_stop(t); return; }   // guarded lends nothing; the trial itself survives it (1.9.12)
    if (t->start) {
        if (how != PB_BORROWED) return;   // unborrowed inside a trial: no evidence
        ++t->seen;
        ++t->seen_total;
        int good = gap_known ? gap_good : !late;
        t->good += good;
        t->good_total += good;
        t->short_gap += gap_short;
        if (t->short_gap >= 2 || (t->seen >= 6 && t->good <= 1) ||
            (t->seen == 12 && t->good < 6))
            pb_backoff(t, actual);
        else if (t->seen == 12) {   // renew: judge the next dozen afresh
            t->seen = t->good = t->short_gap = 0;
            t->start = actual;
        }
        return;
    }
    if (how == PB_BORROWED) return;   // a lease already ended; stale mark
    int span = t->lease_span == 3 ? 3 : 4;
    t->outcomes = ((t->outcomes << 1) | (unsigned)late) & ((1u << span) - 1u);
    unsigned lates = 0;
    for (int i = 0; i < span; i++) lates += (t->outcomes >> i) & 1u;
    // One late earns a trial since 1.9.11 (the phase stays latched
    // late behind a single slip, and the scoring below is what
    // judges it); the two-late pattern is the lease_span 3/4 way back.
    unsigned need = t->lease_span >= 3 ? 2 : 1;
    if (lates >= need && actual >= t->backoff_until) {
        t->start = actual;
        t->seen = t->good = t->short_gap = 0;
        ++t->trials;
    }
}

// The lease to publish for the replay thread: a short expiry the wake
// checks, refreshed at each present. 0 = no borrow. A trial whose
// borrowed frames never arrive (the sleep stayed short in the heavy
// stretch) renews instead of backing off (1.9.12): no evidence is
// not bad evidence, and the wake still lends nothing from a sleep
// of 2 ms or less, so holding the lease open costs nothing until
// the sleep returns. Scored crowding still backs off in pb_observe.
static inline uint64_t pb_request(pb_tracker *t, uint64_t now, uint64_t refresh,
                                  int allowed) {
    if (!allowed) { if (t->legacy_backoff) pb_stop(t); return 0; }
    if (!t->start || !fg_four_period(refresh) || !t->latest ||
        t->latest > now || now - t->latest > 16 * refresh)
        return 0;
    if (now > t->start && now - t->start > 900000000ull) {
        if (t->legacy_backoff) { pb_backoff(t, now); return 0; }
        t->start = now;
        t->seen = t->good = t->short_gap = 0;
        ++t->renewals;
    }
    return now + 55000000ull;
}

// Shorten one pacing sleep. next is the nominal grid wake and stays
// the grid's: the caller still advances its grid from next, never
// from the returned wake, and show_at is not an input here at all.
// cap_ns is the player's cap (already clamped to 3 ms by the caller);
// the borrow is also at most 3/8 of a refresh, as the preroll's is.
static inline uint64_t pb_wake(uint64_t next, uint64_t now, uint64_t period,
                               uint64_t refresh, uint64_t until,
                               uint64_t cap_ns, int *why) {
    if (!fg_four_period(refresh) || period < 2 * refresh - refresh / 8 ||
        period > 7 * refresh + refresh / 8) {
        *why = CW_WHY_PERIOD;
        return next;
    }
    if (now >= until || until - now > 55000000ull) {
        *why = CW_WHY_STALE;
        return next;
    }
    if (next <= now || next - now > period + refresh / 2) {
        *why = CW_WHY_SLEEP;
        return next;
    }
    uint64_t early = 3 * refresh / 8;
    if (early > 3000000) early = 3000000;
    if (early > cap_ns) early = cap_ns;
    if (!early) { *why = CW_WHY_OFF; return next; }
    uint64_t sleep = next - now;
    if (sleep <= 2000000) { *why = CW_WHY_SLEEP; return next; }
    uint64_t borrow;
    if (sleep >= early + 500000) borrow = early;
    else if (early > 1500000)
        borrow = early * (sleep - 2000000) / (early - 1500000);
    else
        borrow = sleep - 2000000 < early ? sleep - 2000000 : early;
    if (!borrow) { *why = CW_WHY_SLEEP; return next; }
    *why = CW_BORROWED;
    return next - borrow;
}
