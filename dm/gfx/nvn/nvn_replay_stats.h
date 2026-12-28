// Single replay worker, nanoseconds. Boundaries are the ends of consecutive
// present pacing calls. This is the worker's timeline, overlapping both the
// game and GPU. In particular, queue age is NOT another slice to add.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t commands, commands_cpu, present, present_cpu, pace, pace_cpu;
    uint64_t empty, blocked;
} nq_replay_frame;

typedef struct {
    nq_replay_frame sum;
    uint64_t elapsed, queue_age, queue_peak;
    unsigned samples, missed;
} nq_replay_window;

typedef struct {
    nq_replay_frame frame;
    nq_replay_window window;
    uint64_t end, epoch;
} nq_replay_stats;

// Wall and CPU clocks have slightly different sampling boundaries.
static inline uint64_t nq_offcpu(uint64_t wall, uint64_t cpu) {
    return wall > cpu ? wall - cpu : 0;
}

static inline int nq_replay_finish(nq_replay_stats *s, uint64_t epoch, uint64_t now,
                                    uint64_t queued, uint64_t started, nq_replay_window *out) {
    nq_replay_frame *f = &s->frame;
    nq_replay_window *w = &s->window;
    // A pause can affect both an in-flight interval and older queued presents.
    if (!s->end || s->epoch != epoch || now <= s->end || !queued || queued > started ||
        started > now || f->commands > now - s->end || f->present > now - s->end ||
        f->pace > now - s->end) {
        ++w->missed;
    } else {
        ++w->samples;
        w->elapsed += now - s->end;
        w->queue_age += started - queued;
        if (started - queued > w->queue_peak) w->queue_peak = started - queued;
        w->sum.commands += f->commands;
        w->sum.commands_cpu += f->commands_cpu;
        w->sum.present += f->present;
        w->sum.present_cpu += f->present_cpu;
        w->sum.pace += f->pace;
        w->sum.pace_cpu += f->pace_cpu;
        w->sum.empty += f->empty;
        w->sum.blocked += f->blocked;
    }
    s->end = now;
    s->epoch = epoch;
    *f = (nq_replay_frame){0};
    if (w->samples + w->missed < 300) return 0;
    *out = *w;
    *w = (nq_replay_window){0};
    return 1;
}
