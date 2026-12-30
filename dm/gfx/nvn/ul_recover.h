// Android unlocked pacing. A delayed GPU query can be the most recent result
// for several game ticks. Only count it once towards three consecutive misses.
// CPU work can independently justify a miss, even with a stale GPU timestamp.
#pragma once
#include <stdint.h>
static inline double ul_late_sample(double cpu, double pipe, double gpu,
                                    uint64_t completed, uint64_t *last) {
    double busy = cpu > pipe ? cpu : pipe;
    if (completed && completed > *last) {
        *last = completed;
        if (gpu > busy) busy = gpu;
    }
    return busy;
}

// A quiet screen can leave GPU clocks low. If clock telemetry is missing,
// try one short 30 FPS interval after it, using the normal trial rollback.
// Leave all explicit caps, other display rates and power policies alone.
static inline int ul_resume_trial(int hz, int kmin, int prior, int proposed,
                                   int allowed, double scale, double gpu,
                                   uint64_t now, uint64_t end, uint64_t after) {
    return allowed && hz == 120 && kmin == 2 && prior >= kmin && prior <= 4 &&
           proposed > 4 && proposed <= 9 && scale == 0 && gpu > 0 &&
           end && now >= end && now - end < 1000000000ull && now >= after;
}
