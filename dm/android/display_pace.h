// Display periods in monotonic nanoseconds. Android describes the game
// window. Vulkan may instead describe a faster variable-refresh timeline.
#pragma once
#include <stdint.h>

#define DP_MIN_NS 4000000ull
#define DP_MAX_NS 17000000ull
#define DP_GRID_MIN_NS 5500000ull
static inline int dp_valid(uint64_t ns) {
    return ns >= DP_MIN_NS && ns <= DP_MAX_NS;
}
static inline int dp_same(uint64_t a, uint64_t b) {
    if (a == b) return 1;
    if (!dp_valid(a) || !dp_valid(b)) return 0;
    return (a > b ? a-b : b-a) * 100 <= (a < b ? a : b);
}
typedef struct {
    uint64_t period;
    int grid;
} dp_choice;
static inline dp_choice dp_pick(uint64_t app, uint64_t vk) {
    if (!dp_valid(app)) app=0;
    if (!dp_valid(vk)) vk=0;
    // Require corroboration for high refresh. Do not lock a 240 Hz
    // compositor timeline to a slower physical display.
    int confirmed = app && vk && dp_same(app,vk);
    int grid = vk >= DP_GRID_MIN_NS && (confirmed || (!app && vk >= 8000000ull));
    return (dp_choice){grid ? vk : app ? app : vk,grid};
}

// The mode callback and swapchain update need not land on the same
// frame. Retry briefly, then only on another display or lifecycle event.
static inline uint64_t dp_retry_ns(uint64_t app, uint64_t vk, unsigned attempt) {
    static const uint64_t wait[] = {60000000ull,240000000ull,700000000ull};
    if (!dp_valid(app) || dp_same(app,vk) || attempt >= sizeof wait / sizeof wait[0]) return 0;
    return wait[attempt];
}

// Retain the nominal start on small misses. Re-anchoring to the time the
// previous frame finished shifts subsequent deadlines even if there is
// enough slack to finish the next frame. A full missed refresh or a long
// stall should immediately rebase. Never make the current image wait.
static inline uint64_t dp_keep_start(uint64_t target, uint64_t now,
                                      uint64_t period, uint64_t refresh) {
    if (!target || now < target || !dp_valid(refresh) || period < 2*refresh-refresh/8)
        return now;
    return now-target < refresh/2 ? target : now;
}
