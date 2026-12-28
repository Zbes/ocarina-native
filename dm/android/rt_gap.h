#pragma once
#include <stdint.h>
#include <stdatomic.h>

// The completion thread already reads the GPU timestamps for cg_stat.
// Two pauses between chunks of one frame indicate a shallow work queue.
// Ignore frame pacing, isolated gaps, long stalls and missing timestamps.
// Publish at most once per frame. A stale hint can only affect scheduling.
typedef struct { uint64_t frame; unsigned hits; } rt_gap_sample;
static _Atomic uint64_t g_rt_gap_stamp;

static inline void rt_gap_note(rt_gap_sample *sample, uint64_t frame, uint64_t gap_ns) {
    if (!frame || gap_ns < 250000 || gap_ns >= 4000000) return;
    if (sample->frame != frame) *sample = (rt_gap_sample){frame, 0};
    if (sample->hits < 2 && ++sample->hits == 2)
        atomic_store_explicit(&g_rt_gap_stamp, frame, memory_order_relaxed);
}

static inline int rt_gap_active(uint64_t frame) {
    uint64_t stamp = atomic_load_explicit(&g_rt_gap_stamp, memory_order_relaxed);
    return stamp && frame >= stamp && frame - stamp <= 3;
}
