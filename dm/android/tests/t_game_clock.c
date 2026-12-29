#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include "../../host/game_clock.h"

static void check_signal_split(void) {
    gc_source s = {0};
    gc_open(&s, CLOCK_MONOTONIC);
    assert(gc_excess(20, 2000020) == 0 && gc_excess(20, 2000021) == 1);
    gc_enter(&s, 3, 100);
    gc_signal(&s, 4000100);
    gc_signal(&s, 5000100);
    gc_point p;
    assert(gc_read(&s, &p) && p.long_ns == 2000000 && p.long_signals == 1);
    gc_finish(&s, 7000100, 0);
    gc_enter(&s, 3, 8000100);
    gc_finish(&s, 11000100, 1);
    assert(gc_read(&s, &p) && p.long_ns == 3000000 && p.long_signals == 1);
    assert(p.wait[2] == 10000000 && p.after_signal == 3000000 && p.timeouts == 1);
    gc_open(&s, CLOCK_MONOTONIC);
    assert(gc_read(&s, &p) && !p.long_ns && !p.long_signals);
    gc_window w = {0};
    p = (gc_point){.wall=100000000, .owner=1, .cpu=100};
    gc_tick(&w, p, 1, 1);
    p.wall += 40000000; p.cpu += 100;
    p.wait[2] = 14000000; p.after_signal = 3000000;
    p.long_ns = 7000000; p.long_signals = 2; p.signals = 2;
    gc_tick(&w, p, 2, 1);
    assert(w.stats.long_ns == 7000000 && w.stats.long_signals == 2);
    assert(w.stats.slow_address-w.stats.slow_resume == 11000000);
    ++p.wall; ++p.long_ns;
    gc_tick(&w, p, 3, 1);
    assert(w.stats.n == 1 && w.stats.missed == 2);
    puts("PASS: address wait split, excess before signal, timeout and slow-frame accounting");
}

int main(void) {
    check_signal_split();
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
