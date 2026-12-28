// Single replay worker, nanoseconds. Boundaries are the ends of consecutive
// present pacing calls. This is the worker's timeline, overlapping both the
// game and GPU. In particular, queue age is NOT another slice to add.
#pragma once
#include <stdint.h>

// A single sleep can have several blocked queue heads. Charge the interval
// only once; simultaneous causes go into mixed, never any single category.
enum { NQ_WAIT_MAPPED = 1, NQ_WAIT_GPU_EVENT = 2, NQ_WAIT_RECEIPT = 4 };

typedef struct {
    uint64_t commands, commands_cpu, present, present_cpu, pace, pace_cpu;
    uint64_t empty, blocked;
    uint64_t mapped, gpu_event, receipt, mixed, poll_timeouts;
} nq_replay_frame;

// Unsignalled stores can release a mapped word. Give short waits two
// earlier opportunities to observe them, then revert to the 1 ms tick.
// A pending GPU write needs its callback, not more frequent polling.
static inline long nq_poll_ns(unsigned reasons, uint64_t elapsed) {
    if (!(reasons & NQ_WAIT_MAPPED)) return 1000000;
    return elapsed < 250000 ? 250000 : elapsed < 750000 ? 500000 : 1000000;
}

static inline void nq_replay_park(nq_replay_frame *f, unsigned reasons, uint64_t ns, int timeout) {
    if (!reasons) { f->empty += ns; return; }
    f->blocked += ns;
    if (reasons == NQ_WAIT_MAPPED) f->mapped += ns;
    else if (reasons == NQ_WAIT_GPU_EVENT) f->gpu_event += ns;
    else if (reasons == NQ_WAIT_RECEIPT) f->receipt += ns;
    else f->mixed += ns;
    if (timeout) ++f->poll_timeouts;
}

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
        w->sum.mapped += f->mapped;
        w->sum.gpu_event += f->gpu_event;
        w->sum.receipt += f->receipt;
        w->sum.mixed += f->mixed;
        w->sum.poll_timeouts += f->poll_timeouts;
    }
    s->end = now;
    s->epoch = epoch;
    *f = (nq_replay_frame){0};
    if (w->samples + w->missed < 300) return 0;
    *out = *w;
    *w = (nq_replay_window){0};
    return 1;
}
