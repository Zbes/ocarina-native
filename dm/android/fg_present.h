// Window-thread presentation policy. Times are CLOCK_MONOTONIC nanoseconds.
// Preserve the measured fallback when the display cadence is unknown.
#pragma once
#include <stdint.h>
#include "fg_clock.h"

typedef struct {
    uint64_t last_real, refresh;
    int odd;   // slots of an odd pair snapped by fg_odd_grid_mid (DM_VK_FG_ODD_GRID), else 0
} fg_grid;

// Mirror nvn_fstep_cap_refreshes in integer nanoseconds, including the
// 1% slack for a panel slightly faster than its nominal refresh. A label
// such as 41 on a 165 Hz screen is a four-refresh hold (41.25 FPS).
static inline unsigned fg_source_slots(int cap, uint64_t r) {
    if (cap < 1 || cap > 60 || r < 4000000 || r > 17000000) return 0;
    uint64_t d = r * (unsigned)cap * 101u;
    return (unsigned)((100000000000ull + d - 1) / d);
}

// The 3/1 and 2/2 controllers require four display periods per source.
// Keep their operation within the 24-56 ms source window in fg_interval.
// An occasional missed or recovered refresh is still a valid sample.
static inline int fg_four_period(uint64_t r) {
    return r >= 6000000 && r <= 14000000;
}
static inline int fg_four_sample(uint64_t r, uint64_t half) {
    return fg_four_period(r) && half >= (3*r - r/8)/2 && half <= (5*r + r/8)/2;
}
static inline int fg_grid_eligible(int cap, uint64_t r, uint64_t half) {
    return fg_source_slots(cap,r) == 4 && fg_four_sample(r,half);
}

// show_at is half a refresh before a latch. Keep that phase when a
// frame misses its slot. Never carry a large stall into the next pair.
static inline uint64_t fg_grid_forward(uint64_t at, uint64_t floor, uint64_t r) {
    if (at >= floor) return at;
    uint64_t rem = (floor - at) % r;
    return floor + (rem ? r - rem : 0);
}

static inline uint64_t fg_grid_mid(fg_grid *g, uint64_t at, uint64_t now,
                                   uint64_t r, uint64_t half, int cap) {
    if (!at || !fg_grid_eligible(cap,r,half) ||
        (at > now && at-now >= 40000000) || (now > at && now-at > 4*r)) {
        *g = (fg_grid){0};
        return at;
    }
    // The real frame of a late pair can run into the next midpoint.
    // Preserve at least one refresh between them, but bound carry to
    // one source period from now, even after a burst of early frames.
    uint64_t floor = now + r/2;
    if (g->last_real && g->refresh && g->refresh+r/64 >= r && r+r/64 >= g->refresh &&
        g->last_real+r > floor && g->last_real+r <= now+3*r)
        floor = g->last_real+r;
    g->refresh = r;
    g->last_real = 0;
    g->odd = 0;   // an even hold's original sits two refreshes on (fg_odd_real_slots), whatever an odd pair before it snapped
    return fg_grid_forward(at, floor, r);
}

// An odd hold (40 fps on a 120 Hz screen: three refreshes a source)
// cannot split evenly: half a source period is 1.5 refreshes, so an
// unsnapped midpoint target lands on a vsync and the compositor picks
// the latch, pair by pair. DM_VK_FG_ODD_GRID=1 (off by default; it
// changes presentation timing and has not been measured on a device)
// snaps the midpoint to the same half-refresh-before-latch phase the
// four-slot grid uses and puts the original two refreshes after it:
// gaps of one then two refreshes, the original on its nominal slot,
// instead of a 1/2 or 2/1 split chosen by jitter. A pair whose
// midpoint target is already past keeps the old behaviour unless
// DM_VK_FG_REBASE=1 also snaps it forward to the next grid phase
// (never more than the stall bound below), so a late pair is rebased
// onto the grid instead of asking for a time in the past.
static inline int fg_odd_eligible(int cap, uint64_t r, uint64_t half) {
    unsigned slots = fg_source_slots(cap,r);
    return slots >= 3 && slots <= 7 && (slots & 1u) && fg_four_period(r) &&
           half >= (slots*r)/2 - r/8 && half <= (slots*r)/2 + r/8;
}
// Refreshes from the snapped midpoint to its original: (slots+1)/2,
// so the original keeps its nominal slot and the gaps are
// (slots-1)/2 then (slots+1)/2 refreshes (1/2 at three slots, 2/3
// at five). Even holds need no snap: half a source period is a whole
// number of refreshes and the midpoint already sits on the grid phase.
static inline unsigned fg_odd_real_slots(const fg_grid *g) {
    return g->odd ? (unsigned)(g->odd + 1) / 2u : 2u;
}
static inline uint64_t fg_odd_grid_mid(fg_grid *g, uint64_t at, uint64_t now,
                                       uint64_t r, uint64_t half, int cap,
                                       int rebase) {
    if (!at || !fg_odd_eligible(cap,r,half) ||
        (at > now && at-now >= 40000000) || (now > at && now-at > 4*r) ||
        (now > at + r/2 && !rebase)) {
        *g = (fg_grid){0};
        return at;
    }
    uint64_t floor = now + r/2;
    if (g->last_real && g->refresh && g->refresh+r/64 >= r && r+r/64 >= g->refresh &&
        g->last_real+r > floor && g->last_real+r <= now+3*r)
        floor = g->last_real+r;
    // The midpoint target sits on a vsync, half a refresh after the
    // grid phase; snapping it half a refresh earlier puts the
    // original (two refreshes after it) on its nominal slot. When
    // that moment is already too near, the snapped midpoint moves
    // whole refreshes later instead: for a pair that is not late, or
    // a late pair under DM_VK_FG_REBASE (the gate above).
    uint64_t snapped = at - r/2;
    if (snapped < floor && now > at && !rebase) { *g = (fg_grid){0}; return at; }
    g->refresh = r;
    g->last_real = 0;
    g->odd = (int)fg_source_slots(cap,r);
    return fg_grid_forward(snapped, floor, r);
}

// This runs only once the GPU has finished writing the intermediate.
// A late completion could otherwise make both outputs eligible together.
// A newer source, if available and overdue, was already checked by the caller.
static inline uint64_t fg_grid_real(fg_grid *g, uint64_t at, uint64_t now) {
    uint64_t r = g->refresh;
    if (!r || !at) return at;
    g->last_real = fg_grid_forward(at, now+r/2, r);
    return g->last_real;
}

// One immediate event-loop turn for a ready original or a wake consumed
// while displaying it. Never busy-poll a refused image or a busy fence.
static inline int fg_poll_ms(int *prompt, int pending, uint64_t acquire, uint64_t now) {
    int first = *prompt;
    *prompt = 0;
    if (!pending) return first ? 0 : 4;
    if (now >= acquire) return first ? 0 : 1;
    uint64_t ms = (acquire-now+999999)/1000000;
    return ms < 4 ? (int)ms : 4;
}

// A report can arrive several calls later or never arrive. Keep the ID
// with each slot so a stale report cannot consume a newer present on wrap.
enum { FG_SOLO, FG_MID, FG_REAL, FG_KINDS, FG_RECORDS = 64 };
typedef struct {
    uint32_t id, trial_epoch;
    uint8_t used, kind, seen, pending, train, lead_hint, from_credit, preroll, borrowed;   // borrowed: pace_borrow.h shortened this original's pace sleep
    uint64_t target, actual;
    uint64_t original, queued, refresh, lock_ns, submit_ns, present_ns;
} fg_present_record;
typedef struct {
    unsigned sent[FG_KINDS], seen[FG_KINDS], late[FG_KINDS];
    unsigned zero, same, older, unknown, expired, partial, rebased, adjusted;
    unsigned missed[FG_KINDS], deferred, mid_pending, mid_returned, relocks, stale;
    unsigned samples, late_ready, tight_pairs, spaced, capped;
    unsigned late_seed, submit_late, slot_kept;
    uint64_t delay_ns;
    unsigned margin_n, shaved, shifted;
    uint64_t wake_ns, prep_ns;
    unsigned timed, original_late, final_late, moved, tight_late, trimmed;
    unsigned gaps[4];
    unsigned scanout, even, even_n, odd_snapped, odd_rebased, quality_holds;
    unsigned preroll_trials, preroll_used, preroll_seen, preroll_even, preroll_backoff;
    unsigned alternating_trials, alternating_seen, alternating_even;
    unsigned phase_13, phase_22, phase_31, phase_other, phase_mid, phase_real;
    unsigned phase_trim, phase_low, phase_blocked, phase_seen, phase_even;
    unsigned ctrl_n, ctrl_even, trial_n, trial_even, rollbacks, held;
    unsigned ready_short, ready_skip, clock_credit;
    unsigned lead_hint, lead_seen, lead_even, credit_pair;
    unsigned sparse_try, sparse_stale, sparse_tight, sparse_hint, sparse_seen, sparse_even;
    uint64_t lock_ns, submit_ns, present_ns, to_display_ns;
    int64_t original_slack_ns, final_slack_ns;
} fg_counts;
// Only eligible two-slot midpoints enter this trial. Compare withheld
// hints with adjusted presentations, using the same eligibility checks.
enum { FG_TRIAL_N = 12, FG_TRIAL_LIMIT = 16 };
typedef struct {
    uint64_t start, until;
    uint32_t epoch, pending;
    unsigned controls, baseline, attempts, seen, even, short_first, opportunities;
} fg_trial;
typedef struct {
    uint64_t start, until;
    uint32_t id;
    unsigned late, seen, even, early, bridge, alternating;
} fg_preroll;
typedef struct {
    fg_present_record slot[FG_RECORDS];
    fg_counts count;
    uint64_t latest, source_refresh;
    int source_cap;
    unsigned pairs, suspect, guarded, quiet, idle;
    unsigned tight, spacing, clean;
    uint64_t margin_ns, wake_at;
    unsigned pressure, reserve_ns;
    int phase_on, phase_bias;
    int trial_on, match_on, headroom_on, lead_pending;
    uint32_t phase_id;
    unsigned phase_history;
    fg_preroll early;
    uint64_t credit_due;
    uint64_t mid_start, ready_cost, ready_at;
    fg_trial trial;
} fg_tracker;

// All three recovery decisions require a recent display report and the
// same four-refresh clock. A reset, mode change, or missing midpoint
// feedback leaves the regular delivery guard in control.
static inline int fg_recovery_live(const fg_tracker *t, uint64_t now, uint64_t r) {
    uint64_t was = t->source_refresh;
    return fg_four_period(r) && fg_source_slots(t->source_cap,r) == 4 &&
           (was > r ? was-r : r-was) <= r/64 &&
           t->latest && t->latest <= now && now-t->latest <= 16*r &&
           !t->guarded && !t->suspect;
}

// A midpoint which would first become eligible *after* its original's
// nominal slot buys no useful lead. Capture this source as a fresh seed
// and present it directly. A solo clears the grid, so even a run of late
// sources cannot suppress generation on consecutive pairs here.
static inline int fg_late_seed(fg_tracker *t, const fg_grid *g, uint64_t now,
                               uint64_t at, uint64_t r, uint64_t half) {
    if (!at || now <= at || !g->last_real || g->last_real > now ||
        !fg_four_sample(r,half) || now-at <= 2*r-r/2 || now-at > 4*r ||
        !fg_recovery_live(t,now,r) || g->refresh+r/64 < r || g->refresh > r+r/64)
        return 0;
    ++t->count.late_seed;
    return 1;
}

// A stalled submit can outlive BOTH scheduled images. fg_plan then
// falls back to a host wait of another half-step. Let the normal fence
// and fg_grid_real choose the next reachable slot immediately. Keep the
// fallback slot.target for fg_overdue so this never shortens the window
// in which the pending original can still be acquired.
static inline uint64_t fg_late_acquire(fg_tracker *t, fg_slot *slot, uint64_t now,
                                       uint64_t mid, uint64_t r, uint64_t half) {
    if (!mid || now <= mid || slot->acquire <= now || !fg_recovery_live(t,now,r) ||
        half != 2*r || now-mid < half || now-mid > 4*r) return 0;
    slot->acquire = now;
    ++t->count.submit_late;
    return mid+half;
}

// The original normally reserves half a refresh before its target
// (itself half a refresh before scanout). If the midpoint fence was
// already signalled by its target, tolerate up to a quarter refresh of
// wake/record jitter. Never take time from a late midpoint or a retry.
static inline uint64_t fg_keep_real(fg_tracker *t, fg_grid *g, uint64_t at,
                                    uint64_t now, uint64_t done) {
    uint64_t r = g->refresh;
    if (done && done <= now && at > now && at-done >= 2*r &&
        at-now >= r/4 && at-now < r/2 && fg_recovery_live(t,now,r)) {
        ++t->count.slot_kept;
        g->last_real = at;
        return at;
    }
    return fg_grid_real(g,at,now);
}

// A single seven-slot target (58 ms at 120 Hz), or a source arriving
// just past the 62 ms cutoff, normally loses three consecutive pairs.
// Keep ONE clock sample only. The hitch still presents a solo original
// and invalidates the old image. The next valid interval can then seed
// a fresh image, never interpolate across the hitch. A second miss,
// pause, serial discontinuity or changed refresh gets the full reset.
static inline uint64_t fg_timed_interval(fg_tracker *t, fg_clock *c, uint64_t n,
                                          uint64_t now, uint64_t target, uint64_t r,
                                          uint64_t previous_r, int recover) {
    fg_clock prev = *c;
    uint64_t half = fg_interval(c,n,now,target,r);
    // A credited hitch can produce a midpoint only after one fresh seed.
    if (!half || (t->credit_due != n+1 && t->credit_due != n)) t->credit_due = 0;
    if (half || !recover || c->stable || prev.stable != 2 || !prev.at ||
        !prev.desired || target <= prev.desired || n != prev.n+1 || now <= prev.at ||
        !fg_four_sample(r,prev.period/2) || previous_r+r/64 < r || previous_r > r+r/64 ||
        t->guarded || t->suspect || !t->latest || t->latest > now || now-t->latest > 16*r)
        return half;
    uint64_t dt = now-prev.at, grid = target-prev.desired;
    if (dt >= 3*r && dt <= 8*r && grid >= 3*r-r/8 && grid <= 7*r+r/8 &&
        (dt >= 62000000 || grid > 56000000)) {
        c->stable = 1;
        ++t->count.clock_credit;
        t->credit_due = n+2;
    }
    return 0;
}

// Keep the original clock's host-side continuity and high-rate checks.
// A display mode or cap switch invalidates both the old pair and its
// delayed feedback. Skip the first source even if both periods look valid.
// For an even hold, fit sub-slot noise only. Odd holds use the measured
// interval, because no whole number of refreshes can split one in half.
static inline void fg_relock(fg_tracker *t);
static inline uint64_t fg_source_interval(fg_tracker *t, fg_clock *c, uint64_t n,
                                           uint64_t now, uint64_t target, uint64_t r,
                                           uint64_t previous_r, int recover, int cap) {
    unsigned slots = fg_source_slots(cap,r);
    uint64_t was = t->source_refresh;
    if (c->at && (t->source_cap != cap || (r > was ? r-was : was-r) > r/64 ||
                  slots != fg_source_slots(cap,was))) {
        *c = (fg_clock){0};
        fg_relock(t);
    }
    t->source_refresh = r;
    t->source_cap = cap;
    uint64_t half = fg_timed_interval(t,c,n,now,target,r,previous_r,recover && slots == 4);
    if (!half || slots < 2 || (slots & 1)) return half;
    uint64_t fit = (slots/2) * r;
    if (fit < 12000000 || fit > 28000000) return half;
    return half >= fit-r/8 && half <= fit+r/8 ? fit : half;
}

// The existing scanout stream skips repeated or out-of-order timestamps.
static inline void fg_count_gap(fg_counts *c, uint64_t gap, uint64_t period) {
    if (!period || !gap) return;
    uint64_t n = (gap + period/2) / period;
    ++c->gaps[n < 2 ? 0 : n < 4 ? n-1 : 3];
}

// Evenness of one scanout gap against the interval the chosen cap (and
// frame generation, when on) promises: within half a refresh of it,
// strictly. The strict bound is what makes an odd hold read as uneven:
// at 40 fps with generation on a 120 Hz screen the promised interval
// is 12.5 ms and every real gap (one or two refreshes) sits exactly
// half a refresh away from it, so even_n grows and even does not,
// while a 30 fps cap's two-refresh gaps land on the promise. An
// unlocked cap promises nothing and is not counted.
static inline void fg_count_even(fg_counts *c, uint64_t gap, uint64_t period,
                                 int cap, int generated) {
    if (!period || !gap || cap < 1 || cap > 120) return;
    uint64_t want = 1000000000ull / ((uint64_t)cap * (generated ? 2u : 1u));
    uint64_t off = gap > want ? gap - want : want - gap;
    ++c->even_n;
    c->even += off < period/2;
}

// DM_VK_FG_QUALITY=1 (off by default): when the scanout gaps stay
// uneven against the cap's promise over a full window, generation
// pauses for a few seconds and the originals present alone, then it
// retries and measures afresh. A quality fallback for a source too
// late to place midpoints evenly, not a default. It judges even holds
// only (1.9.19): at an odd hold (40 fps at 120 Hz, three refreshes a
// source) no midpoint placement makes the gaps even -- the split is
// 1/2 refreshes by construction, with or without the grid snap -- so
// the even share sits far under the line however well generation is
// placed, and the gate would pause it for 3 s every 240 gaps or so.
// The odd hold's experiment is the grid snap above; this one's is an
// even hold (30 fps at 120 Hz), where uneven gaps mean a late source.
// The even counters restart on a cap change (front_android.c), so a
// switch from an odd cap cannot carry its gaps into this judgement.
static inline int fg_quality_eligible(int cap, uint64_t r) {
    unsigned slots = fg_source_slots(cap, r);
    return slots && !(slots & 1u);
}
static inline int fg_quality_hold(unsigned even, unsigned even_n) {
    return even_n >= 240 && (uint64_t)even * 1000u < (uint64_t)even_n * 350u;
}

// The overlay's EVEN share and its window: permille in 64 bits (the
// counters pass 4.29M gaps in a long session, where even*1000 in
// 32 bits wraps), and the window halved past FG_EVEN_WINDOW gaps so
// the share and the quality gate judge recent gaps, not the whole
// session since generation was toggled. Halving keeps the share.
enum { FG_EVEN_WINDOW = 7200 };   // about two minutes of generated gaps at 60 a second
static inline int fg_even_permille(unsigned even, unsigned even_n) {
    return even_n ? (int)((uint64_t)even * 1000u / even_n) : -1;
}
static inline void fg_even_window(unsigned *even, unsigned *even_n) {
    if (*even_n > FG_EVEN_WINDOW) { *even /= 2; *even_n /= 2; }
}

// The midpoint's desired timestamp can be advanced independently of
// the clock that spaces the original. Keep that clock for feedback.
static inline uint64_t fg_mid_clock(const fg_present_record *m) {
    return m->original ? m->original : m->target;
}

// Learn only from spaced originals that missed the *final* target.
// A late midpoint shown for one refresh needs more protection, not less.
// Use the actual slack after vkQueueSubmit, including any queue contention.
static inline int fg_tight_late(const fg_present_record *m, const fg_present_record *p) {
    uint64_t r = p->refresh;
    return p->train && fg_four_period(r) && m->seen &&
           p->target == p->original && p->original == fg_mid_clock(m)+2*r &&
           p->actual >= p->queued && p->actual > p->target+r &&
           p->actual >= m->actual+3*r/2 && p->queued+5*r/8 >= p->original;
}

// Evaluate the optional quarter-refresh hint on the window thread.
// Only previously eligible submissions are tagged. Delayed delivery
// across a reset or decision cannot seed the next comparison.
static inline void fg_trial_reset(fg_tracker *t, uint64_t until) {
    uint32_t epoch = t->trial.epoch + 1u;
    t->trial = (fg_trial){.epoch=epoch ? epoch : 1u, .until=until};
}

static inline void fg_trial_backoff(fg_tracker *t, uint64_t now) {
    ++t->count.rollbacks;
    fg_trial_reset(t, now + 8000000000ull);
}

static inline int fg_trial_hint(fg_tracker *t, uint64_t now) {
    fg_trial *q = &t->trial;
    if (q->start && now > q->start + 4000000000ull) {
        if (q->attempts) fg_trial_backoff(t, now);
        else fg_trial_reset(t, 0);
    }
    if (now < q->until || q->attempts >= FG_TRIAL_LIMIT) return 0;
    if (!q->start) {
        fg_trial_reset(t, 0);
        q->start = now;
    }
    q->pending = q->epoch;
    if (q->controls < FG_TRIAL_N) {
        // Group nearby observations so that a scene change is less likely
        // to put the entire baseline in a different load regime. Never
        // advance more candidates than we have actual baseline reports.
        // With measured headroom a four-control block can span the
        // whole trial. Interleave single opportunities on this path.
        unsigned block = t->headroom_on ? 1u : 4u;
        if (!t->match_on || (q->opportunities++ / block) % 2u == 0 ||
            q->attempts >= q->controls) return 0;
    }
    ++q->attempts;
    return 1;
}

static inline void fg_trial_score(fg_tracker *t, const fg_present_record *m,
                                    uint64_t first, uint64_t second) {
    fg_trial *q = &t->trial;
    if (!t->trial_on || !t->phase_on || t->guarded || t->suspect ||
        !m->trial_epoch || m->trial_epoch != q->epoch || !q->start ||
        t->latest < q->start || t->latest > q->start + 4000000000ull) return;
    unsigned even = first == 2 && second == 2;
    if (!m->original) {
        if (q->controls == FG_TRIAL_N) return;
        ++q->controls;
        q->baseline += even;
        ++t->count.ctrl_n;
        t->count.ctrl_even += even;
        return;
    }
    ++q->seen;
    q->even += even;
    q->short_first += first <= 1;
    ++t->count.trial_n;
    t->count.trial_even += even;
    // End clear failures early. Otherwise require at least half of the
    // pairs to be evenly spaced and two more successes than the control.
    if ((q->seen >= 6 && q->even <= 1) || q->short_first >= 3 ||
        (q->seen == FG_TRIAL_N && (q->even < FG_TRIAL_N/2 || q->even < q->baseline+2)))
        fg_trial_backoff(t, t->latest);
    else if (q->seen == FG_TRIAL_N)
        fg_trial_reset(t, 0); // refresh the baseline as the scene changes
}

// A replay wake, not a presentation-time offset. Leave the nominal grid,
// display targets, and the next period untouched. Borrow only from an
// existing sleep, never spin or create debt after a missed deadline.
static inline uint64_t fg_preroll_wake(uint64_t next, uint64_t now, uint64_t period,
                                        uint64_t refresh, uint64_t until) {
    if (!fg_four_period(refresh) || now >= until ||
        until-now > 55000000 || period < 4*refresh-refresh/8 ||
        period > 4*refresh+refresh/8 || next <= now ||
        next-now > period+refresh/2) return next;
    // Reserve at least 0.5 ms of idle time. Faster panels borrow at
    // most 3/8 of a display period, never more than 3 ms in total.
    uint64_t early = 3*refresh/8;
    if (early > 3000000) early = 3000000;
    if (next-now >= early+500000) return next-early;
    // Ramp continuously from zero at 2 ms to the full advance. Even at
    // the upper edge the remaining sleep is at least 0.5 ms. The shortest
    // eligible refresh gives early >= 2.25 ms, so the divisor is positive.
    return next-now <= 2000000 ? next :
           next-early*(next-now-2000000)/(early-1500000);
}

static inline void fg_preroll_stop(fg_tracker *t, uint64_t until) {
    t->early = (fg_preroll){.until=until};
}

static inline int fg_preroll_allowed(const fg_tracker *t) {
    return t->headroom_on && t->match_on && t->phase_on && t->trial_on &&
           !t->guarded && !t->suspect;
}

// An observation is a previous original, a midpoint and its original.
// A late midpoint can alternate with an even pair when GPU work is close
// to the latch. Allow one intact 2/2 bridge between two measured misses.
// This trial must beat the alternating baseline before it is renewed.
// Grade only source IDs whose replay wait really was shortened. Reject
// stale reports, starts without useful slack, or runs that remain uneven.
static inline void fg_preroll_score(fg_tracker *t, const fg_present_record *m,
                                     const fg_present_record *p, uint64_t first, uint64_t second) {
    fg_preroll *q = &t->early;
    int even = first==2 && second==2;
    if (m->preroll) {
        ++t->count.preroll_seen;
        t->count.preroll_even += even;
    }
    if (!fg_preroll_allowed(t) || t->latest < q->until) {
        q->late=q->bridge=0;
        return;
    }
    if (q->start) {
        if (!m->preroll || m->target <= q->start) return;
        ++q->seen;
        q->even += even;
        q->early += first <= 1;
        if (q->alternating) {
            ++t->count.alternating_seen;
            t->count.alternating_even += even;
        }
        if (q->early >= 2 || (q->seen >= 6 && q->even <= 1) ||
            (q->seen == 12 && q->even < (q->alternating ? 8u : 6u))) {
            ++t->count.preroll_backoff;
            fg_preroll_stop(t,t->latest+2000000000ull);
        } else if (q->seen == 12) {
            q->seen = q->even = q->early = 0;
            q->start = t->latest;
        }
        return;
    }
    if (m->id != q->id+2u) q->late=q->bridge=0;
    q->id=m->id;
    int clean = !m->preroll && !m->from_credit && !m->original &&
                p->target==p->original && p->actual<=p->target+p->refresh;
    if (clean && even && q->late && !q->bridge && m->actual<=m->target+p->refresh) {
        q->bridge=1;
    } else if (!clean || first!=3 || second!=1 || m->actual<=m->target+p->refresh) {
        q->late=q->bridge=0;
    } else if (++q->late >= 2) {
        q->alternating=q->bridge;
        t->count.alternating_trials += q->alternating;
        q->start=t->latest;
        ++t->count.preroll_trials;
    }
}

static inline uint64_t fg_preroll_request(fg_tracker *t, uint64_t now, uint64_t r) {
    if (!fg_preroll_allowed(t) || !fg_four_period(r) ||
        !t->latest || t->latest > now || now-t->latest > 16*r) {
        fg_preroll_stop(t,t->early.until);
        return 0;
    }
    if (!t->early.start || now < t->early.start) return 0;
    if (now-t->early.start > 900000000ull) {
        ++t->count.preroll_backoff;
        fg_preroll_stop(t,now+2000000000ull);
        return 0;
    }
    return now+55000000ull;
}

// Record only consecutive, unadjusted 3/1 and 2/2 observations. An
// intervening 2/2 can separate two late latches in a light scene.
enum { FG_PATTERN_31_22_31 = (1u << 4) | (2u << 2) | 1u };

// A histogram loses the ordering of a short and a long scanout. Match
// the *previous original*, midpoint and original by consecutive IDs.
// Ignore holes, delayed feedback across a stall and other source ratios.
// A signed two-sample filter prevents a single jittery pair changing pace.
static inline void fg_phase_learn(fg_tracker *t, const fg_present_record *m,
                                  const fg_present_record *p) {
    const fg_present_record *a = &t->slot[(m->id-1u) % FG_RECORDS];
    uint64_t r = p->refresh;
    int vote = 0;
    if (!fg_four_period(r) || !m->seen || !a->seen ||
        p->original != fg_mid_clock(m)+2*r ||
        (a->refresh && (a->refresh > r ? a->refresh-r : r-a->refresh) > r/64) ||
        a->kind != FG_REAL || a->id != m->id-1u || !a->target ||
        a->actual >= m->actual || m->actual >= p->actual ||
        p->actual-a->actual > 6*r) {
        t->phase_bias = 0;
        t->phase_history = 0;
        return;
    }
    uint64_t first = (m->actual-a->actual+r/2)/r;
    uint64_t second = (p->actual-m->actual+r/2)/r;
    fg_preroll_score(t,m,p,first,second);
    fg_trial_score(t, m, first, second);
    unsigned observation = first == 3 && second == 1 ? 1u :
                           first == 2 && second == 2 ? 2u : 0u;
    if (!t->phase_on || !t->trial_on || !t->headroom_on || !t->match_on ||
        t->guarded || t->suspect || m->original || !observation)
        t->phase_history = 0;
    else {
        if (m->id != t->phase_id+2u) t->phase_history = 0;
        t->phase_history = ((t->phase_history << 2) | observation) & 63u;
        t->phase_id = m->id;
    }
    if (m->original && m->original > m->target) {
        ++t->count.phase_seen;
        t->count.phase_even += first == 2 && second == 2;
        if (m->lead_hint) {
            ++t->count.lead_seen;
            t->count.lead_even += first == 2 && second == 2;
            if (m->lead_hint == 2) {
                ++t->count.sparse_seen;
                t->count.sparse_even += first == 2 && second == 2;
            }
        }
    }
    if (first == 1 && second == 3) {
        ++t->count.phase_13;
        // A late original previously deferred by the spacing policy.
        if (p->train && p->actual > p->target+r) vote = -1;
    } else if (first == 3 && second == 1) {
        ++t->count.phase_31;
        vote = 1;
    } else if (first == 2 && second == 2) ++t->count.phase_22;
    else ++t->count.phase_other;
    if (!t->phase_on || t->guarded || t->suspect) t->phase_bias = 0;
    else if (!vote) t->phase_bias -= (t->phase_bias > 0) - (t->phase_bias < 0);
    else if (t->phase_bias*vote <= 0) t->phase_bias = vote;
    else t->phase_bias = 2*vote;
}

// A measured 3/1 can also come from a nominal 2/2 with a late latch.
// In that case hint a quarter-refresh earlier, still inside the same
// latch interval. Only a scheduled three-slot gap can give up a full
// slot. Keep at least half a refresh from now for the new request.
static inline uint64_t fg_phase_mid(fg_tracker *t, uint32_t id, uint64_t mid,
                                    uint64_t now, uint64_t r) {
    t->trial.pending = 0;
    t->lead_pending = 0;
    t->mid_start = t->match_on && t->trial_on && t->phase_on ? now : 0;
    // Samples mature eight submits later. Only the next midpoint can
    // consume the pattern, even across ID wrap or a missed report.
    int sparse = t->phase_bias == 1 && t->phase_history == FG_PATTERN_31_22_31 &&
                 id == t->phase_id+10u && t->headroom_on && t->mid_start;
    if (!t->phase_on || (t->phase_bias != 2 && !sparse) || t->guarded || t->suspect ||
        !fg_four_period(r) || !t->latest || t->latest > now ||
        now-t->latest > 16*r) return mid;
    const fg_present_record *a = &t->slot[(id-1u) % FG_RECORDS];
    uint64_t gap = mid > a->target ? mid-a->target : 0;
    int normal = gap >= 2*r-r/64 && gap <= 2*r+r/64;
    if (sparse) {
        ++t->count.sparse_try;
        t->phase_history = 0;  // at most one opportunity per pattern
    }
    if (a->id != id-1u || a->kind != FG_REAL || (!a->used && !a->seen) ||
        !a->target || a->original != a->target ||
        (sparse && !normal) ||
        (!normal && (gap < 3*r-r/64 || gap > 3*r+r/64)) ||
        (a->seen && mid < a->actual+(normal ? 3*r/2 : 5*r/2)-r/64)) {
        ++t->count.phase_blocked;
        return mid;
    }
    uint64_t advance = normal ? r/4 : r;
    uint64_t lead = mid > now ? mid-now : 0;
    int low = lead < advance+r/2;
    int fresh = normal && t->mid_start && t->ready_at && t->ready_at <= now &&
                now-t->ready_at <= 8*r;
    // The previous policy accepted a quarter refresh, or an eighth if
    // the last GPU fence suggested the larger advance would be too early.
    // Retain those choices. For a rejected 2/2 request only, fit a small
    // hint within the measured slack plus a 125 us scheduling reserve.
    int shorter = 0, narrow = 0;
    if (sparse) {
        // Never advance a full slot or relax the measured safety floor.
        // The original target stays on the unmodified presentation grid.
        if (!fresh || !t->ready_cost) {
            ++t->count.sparse_stale;
            return mid;
        }
        uint64_t cost = t->ready_cost > r/2 ? t->ready_cost : r/2;
        if (lead < cost+125000+r/16) {
            ++t->count.sparse_tight;
            return mid;
        }
        advance = r/16;
        narrow = 2;
        low = 0;
    } else if (!low && fresh && lead-advance < t->ready_cost) {
        advance = r/8;
        shorter = 1;
    }
    if (low || (fresh && lead-advance < t->ready_cost)) {
        uint64_t cost = t->ready_cost > r/2 ? t->ready_cost : r/2;
        if (!t->headroom_on || !fresh || !t->ready_cost || lead < cost+125000+r/16) {
            if (low) ++t->count.phase_low;
            else ++t->count.ready_skip;
            return mid;
        }
        advance = lead >= cost+125000+r/8 ? r/8 : r/16;
        narrow = 1;
        shorter = 0;
    }
    if (normal && t->trial_on && !fg_trial_hint(t, now)) {
        ++t->count.held;
        return mid;
    }
    // Attach a tag only to an accepted treatment, never to a control.
    t->lead_pending = narrow;
    t->count.phase_trim += normal;
    t->count.ready_short += shorter;
    ++t->count.phase_mid;
    return mid-advance;
}

// Look eight submissions back. The matching original MUST have a valid
// timestamp. Missing both IDs says nothing about midpoint contention.
// The old slot stays live for a late report until normal 64-ID eviction.
static inline void fg_track_pair(fg_tracker *t, uint32_t id) {
    uint32_t key = id - 8u;
    fg_present_record *m = &t->slot[key % FG_RECORDS];
    const fg_present_record *r = &t->slot[(key+1u) % FG_RECORDS];
    if (m->id != key || m->kind != FG_MID || !m->target || (!m->used && !m->seen) ||
        r->id != key+1u || r->kind != FG_REAL || !r->seen || !r->target) {
        if (m->id == key && m->kind != FG_REAL) {
            t->phase_bias = 0;
            t->phase_history = 0;
        }
        if (t->idle < FG_RECORDS && ++t->idle == FG_RECORDS) {
            t->pairs = t->suspect = t->quiet = t->guarded = 0;
            t->tight = t->spacing = t->clean = 0;
            t->margin_ns = 0;
            t->pressure = t->reserve_ns = 0;
        }
        return;
    }
    t->idle = 0;
    if (m->from_credit && m->seen && r->actual > m->actual)
        ++t->count.credit_pair;
    fg_phase_learn(t,m,r);
    if (m->used) {
        m->pending = 1;
        ++t->count.mid_pending;
        ++t->suspect;
        t->reserve_ns = 0;
    } else if (r->target > fg_mid_clock(m) && r->actual > m->actual && m->actual > fg_mid_clock(m)) {
        // On a four-slot pair, a late midpoint shown for one refresh
        // gives warning before a whole midpoint report goes missing.
        uint64_t half = r->target - fg_mid_clock(m);
        if (fg_four_period(r->refresh) && half == 2*r->refresh &&
            m->actual - fg_mid_clock(m) > half/2 && r->actual - m->actual < 3*half/4) {
            ++t->tight;
            ++t->count.tight_pairs;
        }
    }
    if (fg_tight_late(m,r)) {
        ++t->pressure;
        ++t->count.tight_late;
    }
    if (++t->pairs < 12) return;
    if (t->suspect >= 2 || t->tight >= 4) t->spacing = 1;
    if (!t->suspect && !t->tight && t->spacing) {
        if (++t->clean >= 2) t->spacing = t->clean = 0;
    } else t->clean = 0;
    t->tight = 0;
    if (t->suspect >= 2) t->guarded = 1;
    if (!t->suspect && t->guarded) {
        if (++t->quiet >= 2) t->guarded = t->quiet = 0;
    } else t->quiet = 0;
    if (t->suspect || t->guarded || !t->spacing) t->reserve_ns = 0;
    else if (t->pressure >= 2) {
        t->reserve_ns += 250000;
        if (t->reserve_ns > 1000000) t->reserve_ns = 1000000;
    } else if (!t->pressure) {
        t->reserve_ns = t->reserve_ns > 125000 ? t->reserve_ns-125000 : 0;
    }
    t->pressure = 0;
    t->pairs = t->suspect = 0;
}

// For a four-slot pair only, leave the midpoint in the compositor
// until its target or one refresh at most. Wake via the existing looper.
// The real image keeps its original deadline, with no cumulative debt.
static inline uint64_t fg_guard_acquire(fg_tracker *t, uint64_t now,
                                         uint64_t mid, uint64_t r) {
    if (!t->guarded || !fg_four_period(r) || mid <= now) return now;
    ++t->count.deferred;
    return mid-now > r ? now+r : mid;
}

// fg_grid_real needs half a refresh *after* acquisition and recording.
// The looper rounds its timeout up to whole milliseconds. Reserve another
// 1.25-2.5 ms only at the deadline edge. Follow increased wake/preparation
// costs immediately and decay the high-water mark gradually on clean pairs.
enum { FG_MARGIN_MIN = 1250000, FG_MARGIN_MAX = 2500000 };
static inline uint64_t fg_margin_ns(const fg_tracker *t) {
    return t->margin_ns ? t->margin_ns : FG_MARGIN_MIN;
}

static inline void fg_margin_sample(fg_tracker *t, uint64_t ready, uint64_t prepared,
                                     int adjusted) {
    uint64_t wake = t->wake_at;
    t->wake_at = 0;
    if (!wake || ready < wake || prepared < ready) return;
    ++t->count.margin_n;
    t->count.shifted += !!adjusted;
    t->count.wake_ns += ready-wake;
    t->count.prep_ns += prepared-ready;
    uint64_t old = fg_margin_ns(t);
    uint64_t need = prepared-wake;
    if (need >= FG_MARGIN_MAX) need = FG_MARGIN_MAX;
    else need += 150000;
    if (adjusted && need < old+250000) need = old+250000;
    uint64_t floor = old - (old-FG_MARGIN_MIN+31)/32;
    if (need < floor) need = floor;
    t->margin_ns = need < FG_MARGIN_MAX ? need : FG_MARGIN_MAX;
}

// Called once per timed midpoint, after its existing fence. A deferral
// measured only from submission can already have elapsed by this point.
// Estimate the first reachable latch from the most recent actual scanout.
// Keep a quarter-refresh for latching and half a refresh for the original.
// No deadline or simulation time changes. Never carry a delay to a retry.
static inline uint64_t fg_space_real(fg_tracker *t, uint64_t acquire, uint64_t done,
                                     uint64_t now, uint64_t mid, uint64_t target, uint64_t r,
                                     int margin) {
    t->wake_at = 0;
    uint64_t start = t->mid_start;
    t->mid_start = 0;
    if (!mid || !done || done > now || !fg_four_period(r) ||
        target <= mid || target-mid != 2*r) return acquire;
    // Reuse the existing completion timestamp. Follow queue/GPU pressure
    // immediately and relax over a few frames after an isolated slow pair.
    if (start && done > start) {
        uint64_t cost = done-start;
        if (cost > 2*r) cost = 2*r;
        if (t->ready_at && start >= t->ready_at && start-t->ready_at <= 8*r &&
            cost < t->ready_cost) cost = (cost + 3*t->ready_cost)/4;
        t->ready_cost = cost;
        t->ready_at = done;
    }
    ++t->count.samples;
    t->count.late_ready += done > mid;
    if (!t->spacing || !t->latest || t->latest > now || now-t->latest > 16*r ||
        target <= now || target-now <= r/2 || now-done >= r) return acquire;
    uint64_t floor = done+r/4;
    if (floor < mid) floor = mid;
    uint64_t latch = fg_grid_forward(t->latest,floor,r);
    uint64_t limit = target-r/2;
    if (done+r < limit) limit = done+r;
    uint64_t next = latch < limit ? latch : limit;
    uint64_t before = acquire > now ? acquire : now;
    if (next <= before) return acquire;
    if (margin) {
        uint64_t deadline = target-r/2-fg_margin_ns(t);
        if (next > deadline) {
            ++t->count.shaved;
            if (deadline <= before) return acquire;
            next = deadline;
        }
        // Preserve the guard, the original target and any earlier latch.
        if (t->reserve_ns && !t->guarded && !t->suspect && next > deadline-t->reserve_ns) {
            ++t->count.trimmed;
            next = deadline-t->reserve_ns;
            if (next <= before) return acquire;
        }
        // Repeated 1/3 gaps with a late original. Pull only a voluntary
        // wake, by at most 1/8 refresh, while the midpoint still has its
        // own latch. Never touch a retry, target, guard or late GPU pair.
        if (t->phase_on && t->phase_bias == -2 && !t->guarded && !t->suspect &&
            done <= mid+r/4 && latch <= mid+r && next-before > r/8) {
            next -= r/8;
            ++t->count.phase_real;
        }
        t->wake_at = next;
    }
    ++t->count.spaced;
    t->count.capped += next < latch;
    t->count.delay_ns += next-before;
    return next;
}

static inline int fg_feedback_stale(const fg_tracker *t, uint64_t now) {
    return t->latest && now > t->latest && now-t->latest > 250000000ull;
}
static inline void fg_relock(fg_tracker *t) {
    fg_counts c = t->count;
    ++c.relocks;
    *t = (fg_tracker){.count=c};
}
static inline int fg_before_epoch(fg_tracker *t, uint64_t at, uint64_t epoch) {
    if (!at || at > epoch) return 0;
    ++t->count.stale;
    return 1;
}

static inline void fg_track_submit(fg_tracker *t, uint32_t id, unsigned kind, uint64_t target) {
    fg_present_record *p = &t->slot[id % FG_RECORDS];
    fg_track_pair(t,id);
    if (p->used) {
        ++t->count.expired;
        ++t->count.missed[p->kind];
    }
    *p = (fg_present_record){.id=id,.used=1,.kind=(uint8_t)kind,.target=target};
    ++t->count.sent[kind];
}

static inline void fg_track_mid(fg_tracker *t, uint32_t id, uint64_t target, uint64_t nominal) {
    uint32_t pending = t->trial.pending;
    t->trial.pending = 0;
    fg_track_submit(t,id,FG_MID,target);
    if (target && target <= nominal) t->slot[id % FG_RECORDS].trial_epoch = pending;
    if (target && target < nominal) {
        fg_present_record *m = &t->slot[id % FG_RECORDS];
        m->original = nominal;
        if (t->lead_pending) {
            m->lead_hint = (uint8_t)t->lead_pending;
            ++t->count.lead_hint;
            if (m->lead_hint == 2) ++t->count.sparse_hint;
        }
    }
    t->lead_pending = 0;
}

static inline void fg_credit_submit(fg_tracker *t, uint32_t id, uint64_t n) {
    fg_present_record *m = &t->slot[id % FG_RECORDS];
    if (t->credit_due && t->credit_due == n && m->id == id && m->kind == FG_MID && m->target)
        m->from_credit = 1;
    t->credit_due = 0;
}

// Attach the already sampled CPU timestamps only to an accepted original.
// Keep them with its ID across logging windows, until a display report arrives.
static inline void fg_real_times(fg_tracker *t, uint32_t id, uint64_t original,
                                 uint64_t start, uint64_t locked, uint64_t queued,
                                 uint64_t presented, uint64_t refresh, int train) {
    fg_present_record *p = &t->slot[id % FG_RECORDS];
    if (!p->used || p->id != id || p->kind != FG_REAL || !p->target ||
        !original || !refresh || !queued || locked < start || queued < locked || presented < queued) return;
    p->original = original;
    p->queued = queued;
    p->refresh = refresh;
    p->lock_ns = locked-start;
    p->submit_ns = queued-locked;
    p->present_ns = presented-queued;
    p->train = !!train;
}

static inline void fg_track_report(fg_tracker *t, uint32_t id, uint64_t actual, uint64_t r) {
    fg_present_record *p = &t->slot[id % FG_RECORDS];
    if (!p->used || p->id != id) { ++t->count.unknown; return; }
    p->used = 0;
    if (!actual) { ++t->count.zero; return; }
    p->seen = 1;
    p->actual = actual;
    if (!p->refresh) p->refresh = r;
    if (p->pending) ++t->count.mid_returned;
    ++t->count.seen[p->kind];
    if (p->queued && actual >= p->queued) {
        fg_counts *c = &t->count;
        ++c->timed;
        c->original_late += actual > p->original+p->refresh;
        c->final_late += actual > p->target+p->refresh;
        c->moved += p->target != p->original;
        c->lock_ns += p->lock_ns;
        c->submit_ns += p->submit_ns;
        c->present_ns += p->present_ns;
        c->original_slack_ns += (int64_t)p->original-(int64_t)p->queued;
        c->final_slack_ns += (int64_t)p->target-(int64_t)p->queued;
        c->to_display_ns += actual-p->queued;
    }
    if (p->target && r && actual > p->target && actual-p->target > r)
        ++t->count.late[p->kind];
    if (actual == t->latest) ++t->count.same;
    else if (actual < t->latest) ++t->count.older;
    else t->latest = actual;
}
