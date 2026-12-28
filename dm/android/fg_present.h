// Window-thread presentation policy. Times are CLOCK_MONOTONIC nanoseconds.
// Keep the existing unscheduled and other-refresh paths in fg_clock.h.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t last_real, refresh;
} fg_grid;

static inline int fg_grid_eligible(int cap, uint64_t r, uint64_t half) {
    // Four display periods per source. A single missed or recovered
    // refresh changes the measured interval to three or five periods.
    return cap == 30 && r >= 8150000 && r <= 8500000 &&
           half >= (3*r - r/8)/2 && half <= (5*r + r/8)/2;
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
    return fg_grid_forward(at, floor, r);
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
    uint32_t id;
    uint8_t used, kind;
    uint64_t target;
} fg_present_record;
typedef struct {
    unsigned sent[FG_KINDS], seen[FG_KINDS], late[FG_KINDS];
    unsigned zero, same, older, unknown, expired, partial, rebased, adjusted;
} fg_counts;
typedef struct {
    fg_present_record slot[FG_RECORDS];
    fg_counts count;
    uint64_t latest;
} fg_tracker;

static inline void fg_track_submit(fg_tracker *t, uint32_t id, unsigned kind, uint64_t target) {
    fg_present_record *p = &t->slot[id % FG_RECORDS];
    if (p->used) ++t->count.expired;
    *p = (fg_present_record){id,1,(uint8_t)kind,target};
    ++t->count.sent[kind];
}
static inline void fg_track_report(fg_tracker *t, uint32_t id, uint64_t actual, uint64_t r) {
    fg_present_record *p = &t->slot[id % FG_RECORDS];
    if (!p->used || p->id != id) { ++t->count.unknown; return; }
    p->used = 0;
    if (!actual) { ++t->count.zero; return; }
    ++t->count.seen[p->kind];
    if (p->target && r && actual > p->target && actual-p->target > r)
        ++t->count.late[p->kind];
    if (actual == t->latest) ++t->count.same;
    else if (actual < t->latest) ++t->count.older;
    else t->latest = actual;
}
