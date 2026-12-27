// Only the replay thread updates the window. Workers consult the published
// deadline before reserving tickets, never while holding pipeline resources.
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint64_t last, period, total;
    unsigned count, late, recovering, limited;
} pw_load_window;

// An invalid target, pacing change or loading/pause gap discards history.
// Ignore sub-millisecond jitter. Require both repeated misses and excess
// elapsed time so alternating short and long frames are not double charged.
static inline int pw_pressure(pw_load_window *s, uint64_t now, uint64_t period) {
    uint64_t step = now - s->last;
    if (!s->last || !step || step > 100000000ull || period < 5000000ull ||
        period > 80000000ull || period + 250000ull < s->period || period > s->period + 250000ull) {
        *s = (pw_load_window){.last=now, .period=period};
        return 0;
    }
    s->last = now;
    s->total += step;
    s->late += step > s->period + 1000000ull;
    if (++s->count == 24) {
        if (s->late >= 6 && s->total > 24 * (s->period + 750000ull)) {
            s->limited = 1;
            s->recovering = 0;
        } else if (s->limited && ++s->recovering >= 2) {
            s->limited = s->recovering = 0;
        }
        s->count = s->late = 0;
        s->total = 0;
    }
    return (int)s->limited;
}

// pw_order puts the local compute and retained graphics prefix before
// compute seeds from an existing cache. Other graphics follow the seeds.
static inline int pw_yield_seed(int worker, size_t ticket, size_t compute,
                                size_t local, size_t early, uint64_t now, uint64_t until) {
    return worker >= 2 && early && now < until && ticket >= local + early && ticket < compute + early;
}
