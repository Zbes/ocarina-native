#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include "../../host/game_clock.h"

int main(void) {
    gc_source src = {0};
    gc_point x;
    assert(!gc_read(&src, &x));
    // Synthetic main clock, also test ongoing vs already completed waits.
    gc_open(&src, CLOCK_MONOTONIC);
    uint64_t at = gc_time_ns(CLOCK_MONOTONIC);
    gc_enter(&src, 3, at);
    assert(gc_read(&src, &x) && x.owner == 1 && x.wait[2] == x.wall - at);
    gc_leave(&src, x.wall + 42);
    assert(gc_read(&src, &x) && x.wait[2] >= 42);
    ++src.seq;
    assert(!gc_read(&src, &x) && !x.owner);
    ++src.seq;
    gc_close(&src);
    assert(!gc_read(&src, &x));
    gc_open(&src, CLOCK_MONOTONIC);
    assert(gc_read(&src, &x) && x.owner == 2 && x.wait[2] == 0);

    gc_enter(&src, 3, 100);
    gc_signal(&src, 130);
    gc_signal(&src, 170); // no double count
    gc_finish(&src, 200, 0);
    assert(gc_read(&src, &x) && x.wait[2] == 100 && x.after_signal == 70 && x.signals == 1);
    gc_enter(&src, 3, 300);
    gc_finish(&src, 400, 1);
    assert(gc_read(&src, &x) && x.wait[2] == 200 && x.after_signal == 70 && x.timeouts == 1);
    gc_enter(&src, 3, 500);
    gc_signal(&src, 550);
    assert(gc_read(&src, &x) && x.after_signal == 70+x.wall-550);
    gc_leave(&src, x.wall);
    gc_window split = {0};
    gc_point first = {.wall=1000, .cpu=10, .owner=2};
    gc_tick(&split, first, 1, 2);
    first.wall += 40000000;
    first.wait[2] = 20000000;
    first.after_signal = 2000000;
    first.signals = 2;
    first.timeouts = 3;
    gc_tick(&split, first, 2, 2);
    assert(split.stats.slow_address == 20000000 && split.stats.after_signal == 2000000);
    assert(split.stats.signals == 2 && split.stats.timeouts == 3);
    first.wall += 10; ++first.after_signal;
    gc_tick(&split, first, 3, 2);
    assert(split.stats.n == 1); // impossible signal latency outside an address wait

    gc_window w = {0};
    gc_point p = {.owner=1,.cpu=10,.wall=100};
    gc_tick(&w, p, 1, 5);
    p.wall += 40000000; p.cpu += 5000000;
    p.wait[1] += 20000000;
    gc_tick(&w, p, 2, 5);
    assert(w.stats.slow == 1 && w.stats.slow_cpu == 5000000 && w.stats.slow_off == 35000000);
    assert(w.stats.wait[1] == 20000000 && !w.stats.cpu_over);
    w.stats = (gc_stats){0};
    p.wall += 37000000; p.cpu += 34000000;
    p.wait[3] += 2000000;
    gc_tick(&w, p, 3, 5);
    assert(w.stats.n == 1 && w.stats.cpu_over == 1 && !w.stats.slow);
    assert(w.stats.wait[3] == 2000000 && w.stats.offcpu == 3000000);
    p.wall += 9000000000ull;
    gc_tick(&w, p, 4, 6); // suspended
    p.wall += 12; ++p.owner;
    gc_tick(&w, p, 5, 6);
    p.wall += 12;
    gc_tick(&w, p, 7, 6); // frame gap
    p.wall += 12; --p.cpu;
    gc_tick(&w, p, 8, 6);
    p.wall += 12; p.wait[0] += 13;
    gc_tick(&w, p, 9, 6);
    gc_tick(&w, (gc_point){0}, 10, 6);
    assert(w.stats.missed == 6 && w.stats.n == 1);
    puts("PASS: guest main CPU, off-CPU and split service waits, clock gaps and resume");
    return 0;
}
