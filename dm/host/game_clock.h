// Guest main-thread accounting, sampled once per game frame. Only the main
// guest writes this state. The presenter never acquires the scheduler lock.
#pragma once
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>

enum { GC_WAITS = 4 }; // lock, condition, address, synchronization
typedef struct {
    _Atomic unsigned seq;
    _Atomic int live;
    _Atomic clockid_t clock;
    _Atomic uint64_t owner, start, total[GC_WAITS];
    _Atomic unsigned kind;
} gc_source;
typedef struct {
    uint64_t owner, wall, cpu, wait[GC_WAITS];
} gc_point;
typedef struct {
    uint64_t wall, cpu, offcpu, wait[GC_WAITS], slow_cpu, slow_off;
    unsigned n, slow, missed, cpu_over;
} gc_stats;
typedef struct {
    gc_point prev;
    uint64_t frame, epoch;
    gc_stats stats;
} gc_window;

// Publish the clock id, never a pthread pointer. Thread shutdown invalidates
// outstanding samples. A new owner starts a new series even after tid reuse.
static inline void gc_open(gc_source *s, clockid_t id) {
    ++s->seq;
    ++s->owner;
    s->clock = id;
    for (int i=0; i<GC_WAITS; ++i) s->total[i] = 0;
    s->start = 0;
    s->live = 1;
    ++s->seq;
}
static inline void gc_close(gc_source *s) {
    ++s->seq;
    s->live = 0;
    ++s->seq;
}
static inline void gc_enter(gc_source *s, unsigned kind, uint64_t at) {
    ++s->seq;
    s->kind = kind;
    s->start = at;
    ++s->seq;
}
static inline void gc_leave(gc_source *s, uint64_t at) {
    ++s->seq;
    uint64_t start = s->start;
    unsigned k = s->kind;
    if (start && at >= start && k && k <= GC_WAITS)
        s->total[k-1] += at - start;
    s->start = 0;
    ++s->seq;
}
static inline uint64_t gc_time_ns(clockid_t id) {
    struct timespec ts;
    if (clock_gettime(id, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}
static inline int gc_read(gc_source *s, gc_point *out) {
    for (int attempt=0; attempt<2; ++attempt) {
        unsigned seq = s->seq;
        if ((seq & 1u) || !s->live) continue;
        gc_point p = {0};
        p.owner = s->owner;
        p.cpu = gc_time_ns(s->clock);
        p.wall = gc_time_ns(CLOCK_MONOTONIC);
        for (int i=0; i<GC_WAITS; ++i) p.wait[i] = s->total[i];
        uint64_t start = s->start;
        unsigned k = s->kind;
        if (seq != s->seq || !p.wall || !p.cpu) continue;
        // Split an ongoing wait at the sampling boundary, once per interval.
        if (start && start < p.wall && k && k <= GC_WAITS) p.wait[k-1] += p.wall-start;
        *out = p;
        return 1;
    }
    *out = (gc_point){0};
    return 0;
}

static inline void gc_tick(gc_window *w, gc_point p, uint64_t frame, uint64_t epoch) {
    gc_point a = w->prev;
    int contiguous = w->epoch == epoch && frame == w->frame + 1;
    w->prev = p;
    w->frame = frame;
    w->epoch = epoch;
    gc_stats *s = &w->stats;
    if (!contiguous || !p.owner || p.owner != a.owner || !a.wall ||
        !p.cpu || !a.cpu || p.cpu < a.cpu || p.wall <= a.wall) { ++s->missed; return; }
    uint64_t wall = p.wall-a.wall, cpu = p.cpu-a.cpu, remaining = wall;
    for (int i=0; i<GC_WAITS; ++i) {
        if (p.wait[i] < a.wait[i] || p.wait[i]-a.wait[i] > remaining) { ++s->missed; return; }
        remaining -= p.wait[i]-a.wait[i];
    }
    // Clock reads are not simultaneous. Tolerate sub-millisecond skew only.
    if (cpu > wall + 500000) { ++s->missed; return; }
    if (cpu > wall) cpu = wall;
    for (int i=0; i<GC_WAITS; ++i) s->wait[i] += p.wait[i]-a.wait[i];
    ++s->n;
    s->wall += wall; s->cpu += cpu; s->offcpu += wall-cpu;
    s->cpu_over += cpu > 33333333;
    if (wall > 37500000) {
        ++s->slow; s->slow_cpu += cpu; s->slow_off += wall-cpu;
    }
}
