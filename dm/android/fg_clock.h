// Presentation time only. No changes to simulation, input or the game's clock.
#pragma once
#include <stdint.h>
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
