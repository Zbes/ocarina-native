#pragma once
#include <stdint.h>

// Protected by the same mutex as the completed timeline and its condition.
// Zero denotes no outstanding request. A waiter owns a positive target
// because the caller already tested completed < target under the mutex.
typedef struct {
    uint64_t first, idle, early, broadcasts;
    unsigned sleeping;
} fence_notify;

static inline void fence_arm(fence_notify *s, uint64_t target) {
    if (!s->first || target < s->first) s->first = target;
    ++s->sleeping;
}

static inline void fence_return(fence_notify *s) {
    // A timeout can leave a smaller minimum than necessary. At worst it
    // causes one extra broadcast. Never raise it past a sleeping waiter.
    if (!--s->sleeping) s->first = 0;
}

static inline int fence_publish(fence_notify *s, uint64_t done, int filter) {
    if (filter && !s->first) { ++s->idle; return 0; }
    if (filter && done < s->first) { ++s->early; return 0; }
    // Broadcast wakes *all* current waiters. Each must test the predicate
    // again and arm before sleeping again, still under the same mutex.
    s->first = 0;
    ++s->broadcasts;
    return 1;
}
