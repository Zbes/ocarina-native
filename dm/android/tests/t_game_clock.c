#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include "../../host/game_clock.h"

static void check_senders(void) {
    gc_source s = {0};
    gc_point p;
    gc_open(&s, CLOCK_MONOTONIC);
    gc_enter(&s, 3, 100);
    gc_signal_from(&s, 2000100, 7); // at threshold
    gc_finish(&s, 3000100, 0);
    gc_enter(&s, 3, 4000100);
    gc_signal_from(&s, 10000100, 8);
    gc_signal_from(&s, 11000100, 9); // duplicate
    gc_finish(&s, 12000100, 0);
    assert(gc_read(&s, &p) && p.signals==2 && p.long_signals==1);
    assert(p.recent[0].tid==8 && p.recent[0].excess==4000000);

    // An ongoing wait spans two ticks. Only the second knows the sender.
    gc_window w = {0};
    p = (gc_point){.owner=1, .wall=100, .cpu=10};
    gc_tick(&w, p, 1, 1, 30);
    p.wall += 4000000; p.wait[2] += 4000000; p.long_ns += 2000000;
    gc_tick(&w, p, 2, 1, 30);
    assert(!w.stats.wake_total && w.stats.long_ns==2000000);
    p.wall += 12000000; p.wait[2] += 12000000; p.long_ns += 8000000;
    p.long_signals = p.signals = 3;
    p.recent[0] = (gc_wake){8, 100, 4000000};
    p.recent[1] = (gc_wake){7, 6000100, 1000000};
    p.recent[2] = (gc_wake){7, 9000100, 5000000};
    gc_tick(&w, p, 3, 1, 30);
    ++p.wall;
    gc_tick(&w, p, 4, 1, 30);
    gc_sender top = w.stats.senders[w.stats.top];
    assert(w.stats.wake_total==10000000 && !w.stats.wake_lost);
    assert(top.tid==7 && top.n==2 && top.ns==6000000);
    assert(!w.stats.slow_frames[w.stats.top]);
    gc_stats late = {0};
    gc_attribute(&late, &p, 0, 100, 1);
    assert(late.senders[late.top].n==2 && late.slow_frames[late.top]==1);
    assert(late.slow_frames[0]==1 && late.slow_frames[1]==1);
    // Multiple long signals count as one late frame but all their time matters.
    assert(late.slow_excess[0]==4000000 && late.slow_excess[1]==6000000);
    assert(!w.stats.slow_excess[0] && !w.stats.slow_excess[1]);
    p.wall += 5000000000ull;
    gc_tick(&w, p, 5, 2, 30);
    p.wall += 1000000; p.wait[2] += 1000000; p.long_ns += 1000000;
    p.recent[3] = (gc_wake){9, 16000101, 4999000000ull};
    ++p.signals; ++p.long_signals;
    gc_tick(&w, p, 6, 2, 30);
    assert(w.stats.wake_lost==1 && w.stats.wake_total==10000000);

    // More than one ring between samples, no unbounded scan or misattribution.
    gc_stats stats = {0};
    for (unsigned i=0; i<GC_HISTORY; ++i) p.recent[i] = (gc_wake){11, 200, 20};
    p.long_signals = GC_HISTORY + 5;
    gc_attribute(&stats, &p, 0, 100, 1);
    assert(stats.wake_lost==5 && stats.wake_total==GC_HISTORY*20);
    assert(stats.senders[stats.top].n==GC_HISTORY);
    gc_open(&s, CLOCK_MONOTONIC);
    assert(gc_read(&s, &p) && !p.long_signals && !p.recent[0].tid);
    puts("PASS: guest signaller attribution, split waits, pause, ring overflow and reset");
}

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
    gc_tick(&w, p, 1, 1, 30);
    p.wall += 40000000; p.cpu += 100;
    p.wait[2] = 14000000; p.after_signal = 3000000;
    p.long_ns = 7000000; p.long_signals = 2; p.signals = 2;
    gc_tick(&w, p, 2, 1, 30);
    assert(w.stats.long_ns == 7000000 && w.stats.long_signals == 2);
    assert(w.stats.slow_address-w.stats.slow_resume == 11000000);
    ++p.wall; ++p.long_ns;
    gc_tick(&w, p, 3, 1, 30);
    assert(w.stats.n == 1 && w.stats.missed == 2);
    puts("PASS: address wait split, excess before signal, timeout and slow-frame accounting");
}

int main(void) {
    check_senders();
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
    gc_tick(&split, first, 1, 2, 30);
    first.wall += 40000000;
    first.wait[2] = 20000000;
    first.after_signal = 2000000;
    first.signals = 2;
    first.timeouts = 3;
    gc_tick(&split, first, 2, 2, 30);
    assert(split.stats.slow_address == 20000000 && split.stats.after_signal == 2000000);
    assert(split.stats.signals == 2 && split.stats.timeouts == 3);
    first.wall += 10; ++first.after_signal;
    gc_tick(&split, first, 3, 2, 30);
    assert(split.stats.n == 1); // impossible signal latency outside an address wait

    gc_window w = {0};
    gc_point p = {.owner=1,.cpu=10,.wall=100};
    gc_tick(&w, p, 1, 5, 30);
    p.wall += 40000000; p.cpu += 5000000;
    p.wait[1] += 20000000;
    gc_tick(&w, p, 2, 5, 30);
    assert(w.stats.slow == 1 && w.stats.slow_cpu == 5000000 && w.stats.slow_off == 35000000);
    assert(w.stats.wait[1] == 20000000 && !w.stats.cpu_over);
    w.stats = (gc_stats){0};
    p.wall += 37000000; p.cpu += 34000000;
    p.wait[3] += 2000000;
    gc_tick(&w, p, 3, 5, 30);
    assert(w.stats.n == 1 && w.stats.cpu_over == 1 && !w.stats.slow);
    assert(w.stats.wait[3] == 2000000 && w.stats.offcpu == 3000000);
    p.wall += 9000000000ull;
    gc_tick(&w, p, 4, 6, 30); // suspended
    p.wall += 12; ++p.owner;
    gc_tick(&w, p, 5, 6, 30);
    p.wall += 12;
    gc_tick(&w, p, 7, 6, 30); // frame gap
    p.wall += 12; --p.cpu;
    gc_tick(&w, p, 8, 6, 30);
    p.wall += 12; p.wait[0] += 13;
    gc_tick(&w, p, 9, 6, 30);
    gc_tick(&w, (gc_point){0}, 10, 6, 30);
    assert(w.stats.missed == 6 && w.stats.n == 1);
    // The slow threshold follows the hold: a 33.3 ms one-refresh slip
    // is on time at the 30 cap and slow at the 40 cap (28.125 ms).
    assert(gc_slow_ns(30) == 37500000 && gc_slow_ns(40) == 28125000);
    assert(gc_slow_ns(0) == 37500000);
    gc_window cap40 = {0};
    gc_point q = {.owner=1,.cpu=10,.wall=100};
    gc_tick(&cap40, q, 1, 7, 40);
    q.wall += 33333333; q.cpu += 5000000;
    gc_tick(&cap40, q, 2, 7, 40);
    assert(cap40.stats.slow == 1 && cap40.stats.slow_cpu == 5000000);
    q.wall += 25000000; q.cpu += 5000000;
    gc_tick(&cap40, q, 3, 7, 40);
    assert(cap40.stats.n == 2 && cap40.stats.slow == 1);
    puts("PASS: guest main CPU, off-CPU and split service waits, clock gaps and resume");
    puts("PASS: slow threshold follows the cap hold (40-cap slip counts)");
    return 0;
}
