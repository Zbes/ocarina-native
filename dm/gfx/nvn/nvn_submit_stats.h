// Submission callers serialize under g_nvn_capture_mu. Keep the sums there and log
// a detached snapshot after enqueue. Times use nanoseconds. A queue wait can
// overlap the replay and other callers, so these are not additive frame costs.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t first, calls, wait_ns, wall_ns, cpu_ns, wait_peak_ns, wall_peak_ns;
} nq_submit_stats;

static inline int nq_submit_sample(nq_submit_stats *s, uint64_t frame, uint64_t wait,
                                   uint64_t wall, uint64_t cpu, nq_submit_stats *out) {
    // The frame was read before taking the mutex. A late arrival can belong
    // to the preceding window. Do not let an unsigned subtraction roll over.
    int ready = s->calls && frame >= s->first && frame - s->first >= 300;
    if (ready) {
        *out = *s;
        *s = (nq_submit_stats){0};
    }
    if (!s->calls) s->first = frame;
    s->calls++;
    s->wait_ns += wait;
    s->wall_ns += wall;
    s->cpu_ns += cpu;
    if (wait > s->wait_peak_ns) s->wait_peak_ns = wait;
    if (wall > s->wall_peak_ns) s->wall_peak_ns = wall;
    return ready;
}
