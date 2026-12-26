// Presentation time only. No changes to simulation, input or the game's clock.
#pragma once
#include <stdint.h>
#include <stdatomic.h>

// The low bit is the requested mode. Each actual switch advances the
// revision, so a quick off/on between draws still invalidates old history.
static inline unsigned fg_select(_Atomic unsigned *revision, int set) {
    unsigned r=atomic_load(revision);
    if (set==0 || set==1) {
        while ((int)(r&1u)!=set) {
            if (atomic_compare_exchange_weak(revision,&r,r+1u)) return r+1u;
        }
    }
    return r;
}

// A timed frame may be queued long before its actual presentation target.
// With host pacing, wait until the half step before attempting to acquire.
typedef struct { uint64_t acquire, target; } fg_slot;
static inline fg_slot fg_plan(uint64_t now, uint64_t requested, uint64_t half) {
    if (requested && requested+half>now && requested<now+40000000)
        return (fg_slot){now, requested+half};
    return (fg_slot){now+half, now+half};
}
// If the compositor has already refused a buffer, yield at the target.
// Otherwise allow one half-step of jitter. Only yield to a newer source.
static inline int fg_overdue(fg_slot slot, uint64_t now, uint64_t half, int refused) {
    return now>=slot.target && (refused || now-slot.target>=half);
}

typedef struct { uint64_t n, at, desired, period; unsigned stable; } fg_clock;
static inline uint64_t fg_interval(fg_clock *c, uint64_t n, uint64_t at, uint64_t desired, uint64_t refresh) {
    uint64_t dt = at-c->at, grid = desired-c->desired;
    int continuous = c->at && n==c->n+1 && at>c->at && dt<62000000;
    int timed = desired && c->desired && desired>c->desired;
    c->n=n; c->at=at; c->desired=desired;
    if (timed) dt=grid;
    // Bypass movies and native high frame rates. Hysteresis absorbs a
    // single late/early pair in a 30 Hz stream without accumulating debt.
    if (!continuous || dt<19500000 || dt>56000000 || refresh>20000000 ||
        (c->stable<2 && dt<24000000)) {
        c->stable=0; c->period=0; return 0;
    }
    c->period = !c->period || timed ? dt : (c->period*3+dt)/4;
    if (c->stable<2) c->stable++;
    if (c->stable<2 || c->period<24000000 ||
        (refresh && c->period+1500000 < 2*refresh)) return 0;
    return c->period/2;
}
