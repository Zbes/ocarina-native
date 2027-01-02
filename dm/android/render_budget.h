// Decisions only. GPU completion owns the gap tracker, replay owns the
// cleanup budgets. Never wait for a sample or retain a pointer to a victim.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t frame, gap_ns, peak_ns;
    unsigned samples, quiet, backoff;
} rb_gaps;

// A successful fence-only submission has no command buffer or timestamps.
// Preserve continuity over it, but never count it as either work or idle.
enum { RB_INVALID, RB_TIMED, RB_FENCE };
static inline int rb_completion(int ok, int empty, int tagged, int timestamps) {
    if (!ok) return RB_INVALID;
    if (empty && !tagged && !timestamps) return RB_FENCE;
    return !empty && tagged && timestamps ? RB_TIMED : RB_INVALID;
}

// Count adjacent valid submissions, including overlapping ones (zero gap).
// An isolated long gap must revoke a grant even in a very busy frame.
static inline int rb_gap_note(rb_gaps *s, uint64_t ns) {
    ++s->samples;
    if (ns > s->peak_ns) s->peak_ns = ns;
    s->gap_ns += ns;
    return s->peak_ns > 1100000 || s->gap_ns > 2500000;
}

// Publish the last completed frame + 1 only after consecutive frames with
// little idle time inside the frame. A timestamp reset, a missing frame or
// an idle burst revokes the grant. Always ignore the inter-frame pace gap.
static inline uint64_t rb_gap_close(rb_gaps *s, uint64_t next) {
    uint64_t grant = 0;
    if (s->samples < 8 || next != s->frame + 1 || s->gap_ns > 2500000 ||
        s->peak_ns > 1100000) {
        s->quiet = 0;
        s->backoff = 4;
    } else if (s->backoff) {
        --s->backoff;
    } else if (s->gap_ns <= 2250000 && s->gap_ns <= 55000ull * s->samples) {
        if (s->quiet < 3) ++s->quiet;
        if (s->quiet == 3) grant = next;
    } else s->quiet = 0;
    s->frame = next;
    s->samples = 0;
    s->gap_ns = s->peak_ns = 0;
    return grant;
}

static inline int rb_extend(uint64_t grant, uint64_t frame, unsigned draws,
                            unsigned mark, int queued, int active) {
    // One chunk ahead only. Preserve the early boundary, hard cap and
    // immediate cut with an empty queue. Stale timing cannot extend a pass.
    return grant && frame >= grant && frame - grant <= 2 && active && queued == 1 &&
           draws >= mark && draws - mark < 8;
}

typedef struct { uint64_t frame, seq; unsigned count; } rb_trials;
// At most two distinct passes per frame. Rechecking the same chunk at
// each draw still requires a fresh queue depth and a valid timing grant.
static inline int rb_trial(rb_trials *t, uint64_t frame, uint64_t seq) {
    if (frame != t->frame) { t->frame = frame; t->count = 0; }
    if (t->count && seq == t->seq) return 1;
    if (t->count >= 2) return 0;
    t->seq = seq;
    ++t->count;
    return 2;
}

// Only age-based retirement can be spread. If memory is scarce or unknown,
// the device is in a reduced RAM mode, or a hard budget is exceeded,
// process everything synchronously as before. Drain any backlog on pass 4.
static inline unsigned rb_cleanup_limit(int pressure, uint64_t avail_mib, int reduced,
                                        int over_budget, unsigned retries) {
    return pressure || avail_mib < 4096 || reduced || over_budget || retries >= 3 ? UINT32_MAX : 64u;
}
static inline int rb_admit(unsigned *remaining, unsigned *delayed) {
    if (*remaining) { --*remaining; return 1; }
    ++*delayed;
    return 0;
}

// The present sweep's spare list (1.9.12): expired spares and the
// over-cap trim shared no budget, so a scene transition could queue
// every expired spare's vkFreeMemory on the completion thread in
// one present, beside the eviction scan's own work. Sixteen a
// present drains a transition's spares in a few presents; memory
// pressure, a reduced RAM mode or little available memory frees
// everything at once, as the cleanup limit above does. The caller
// passes UINT32_MAX itself where DM_VK_PRESENT_SWEEP_BUDGET=0 asks
// for the old sweep.
static inline unsigned rb_spare_limit(int pressure, uint64_t avail_mib, int reduced) {
    return pressure || avail_mib < 4096 || reduced ? UINT32_MAX : 16u;
}
