// Android presenting-thread intervals, in nanoseconds. The frame starts on
// return from PresentTexture and stops on entry to the next PresentTexture.
// Wall and thread CPU describe the same interval. Submit lock and copy times
// are subsets of submit time. None of this feeds the pacer.
#pragma once
#include <stdint.h>
#include "../../host/present_wait.h"

typedef struct { uint64_t wall, cpu; } nc_clock;
typedef enum { NC_SUBMIT, NC_ACQUIRE, NC_WAIT, NC_KINDS } nc_kind;
typedef struct {
    uint64_t wall, cpu, api[NC_KINDS], api_cpu, lock, copy, copy_cpu;
    unsigned submits;
    pw_stats waits; // Per-frame only. A window has no unique wake source.
} nc_sample;
typedef struct {
    nc_clock start;
    uint64_t frame, epoch;
    nc_sample s;
    int invalid;
} nc_caller;
typedef struct { nc_sample sum; unsigned n, missed; } nc_window;

static inline void nc_begin(nc_caller *c, uint64_t frame, uint64_t epoch, nc_clock at) {
    *c = (nc_caller){.start=at, .frame=frame, .epoch=epoch};
}

static inline void nc_api(nc_caller *c, nc_kind kind, nc_clock start, nc_clock end) {
    if (!start.cpu || end.cpu < start.cpu || end.wall < start.wall) {
        c->invalid = 1;
        return;
    }
    c->s.api[kind] += end.wall - start.wall;
    c->s.api_cpu += end.cpu - start.cpu;
}

static inline void nc_copy(nc_caller *c, uint64_t lock, uint64_t wall, uint64_t cpu) {
    c->s.lock += lock;
    c->s.copy += wall;
    c->s.copy_cpu += cpu;
    ++c->s.submits;
}

static inline uint64_t nc_api_wall(const nc_sample *s) {
    return s->api[NC_SUBMIT] + s->api[NC_ACQUIRE] + s->api[NC_WAIT];
}

// Clock sampling can report a few more CPU ticks than wall ticks. These
// deltas include scheduler descheduling and any uninstrumented blocking.
static inline uint64_t nc_offcpu(uint64_t wall, uint64_t cpu) {
    return wall > cpu ? wall - cpu : 0;
}

// A presenter switch leaves a gap in this thread's frame numbers. Never
// subtract different threads' CPU clocks or bridge a suspend/resume.
static inline nc_sample nc_end(nc_caller *c, uint64_t frame, uint64_t epoch, nc_clock at) {
    nc_sample s = c->s;
    if (!c->start.cpu || c->invalid || frame != c->frame || epoch != c->epoch ||
        at.wall <= c->start.wall || at.cpu < c->start.cpu) return (nc_sample){0};
    s.wall = at.wall - c->start.wall;
    s.cpu = at.cpu - c->start.cpu;
    // Detect nested measurements and broken clocks instead of wrapping.
    if (nc_api_wall(&s) > s.wall || s.api_cpu > s.cpu ||
        s.copy_cpu > s.api_cpu || s.copy > s.api[NC_SUBMIT] ||
        s.lock > s.api[NC_SUBMIT] - s.copy) return (nc_sample){0};
    return s;
}

static inline void nc_add(nc_window *w, const nc_sample *s) {
    if (!s->wall) { ++w->missed; return; }
    ++w->n;
    nc_sample *a = &w->sum;
    a->wall += s->wall; a->cpu += s->cpu; a->api_cpu += s->api_cpu;
    for (int i=0; i<NC_KINDS; ++i) a->api[i] += s->api[i];
    a->lock += s->lock; a->copy += s->copy; a->copy_cpu += s->copy_cpu;
    a->submits += s->submits;
}
