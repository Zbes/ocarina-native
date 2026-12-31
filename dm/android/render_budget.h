// Decisions only. GPU completion owns the gap tracker, replay owns the
// cleanup budgets. Never wait for a sample or retain a pointer to a victim.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t frame, gap_ns;
    unsigned samples, quiet, backoff;
} rb_gaps;

// Publish the last completed frame + 1 only after consecutive frames with
// little idle time inside the frame. A timestamp reset, a missing frame or
// an idle burst revokes the grant. Always ignore the inter-frame pace gap.
static inline uint64_t rb_gap_close(rb_gaps *s, uint64_t next) {
    uint64_t grant = 0;
    if (s->samples < 8 || next != s->frame + 1 || s->gap_ns > 500000) {
        s->quiet = 0;
        s->backoff = 30;
    } else if (s->backoff) {
        --s->backoff;
    } else if (s->gap_ns <= 180000) {
        if (s->quiet < 8) ++s->quiet;
        if (s->quiet == 8) grant = next;
    } else s->quiet = 0;
    s->frame = next;
    s->samples = 0;
    s->gap_ns = 0;
    return grant;
}

static inline int rb_extend(uint64_t grant, uint64_t frame, unsigned draws,
                            unsigned mark, int queued, int active) {
    // One chunk ahead only. Preserve the early boundary, hard cap and
    // immediate cut with an empty queue. Stale timing cannot extend a pass.
    return grant && frame >= grant && frame - grant <= 2 && active && queued == 1 &&
           draws >= mark && draws - mark < 16;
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
