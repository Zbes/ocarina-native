#include <assert.h>
#include <stdio.h>
#include "../hitch_burst.h"

static void delayed_gpu(void) {
    dm_hitch_gate g = {0};
    dm_hitch_skips s;
    assert(dm_hitch_step(&g, 120.0, 3500, 100.0, &s) == DM_HITCH_SKIP);
    assert(dm_hitch_step(&g, 127.085, 3515, 344.22, &s) == DM_HITCH_FIRST);
    assert(!s.count);
    // The earlier GPU spike must not mask a longer following frame.
    assert(dm_hitch_step(&g, 128.002, 3516, 917.44, &s) == DM_HITCH_SEVERE);
    assert(!s.count);
    // A quiet period rearms all slots.
    assert(dm_hitch_step(&g, 135.00, 3600, 108, &s) == DM_HITCH_FIRST);
    assert(dm_hitch_step(&g, 135.25, 3601, 250, &s) == DM_HITCH_SEVERE);
    assert(dm_hitch_step(&g, 135.50, 3602, 400, &s) == DM_HITCH_SKIP);
    assert(dm_hitch_step(&g, 135.75, 3603, 500, &s) == DM_HITCH_CRITICAL);
    assert(s.count == 1 && s.frame == 3602 && s.peak_ms == 400);
    assert(dm_hitch_step(&g, 136.00, 3604, 105, &s) == DM_HITCH_FIRST);
    assert(!s.count);
}

static void peak_and_reset(void) {
    dm_hitch_gate g = {0};
    dm_hitch_skips s;
    assert(dm_hitch_step(&g, 0, 4, 110, &s) == DM_HITCH_FIRST);
    assert(!dm_hitch_step(&g, 0.125, 5, 149, &s));
    assert(!dm_hitch_step(&g, 0.25, 6, 201, &s));
    assert(!dm_hitch_step(&g, 0.5, 7, 130, &s));
    assert(!dm_hitch_step(&g, 1.25, 8, 16, &s));
    assert(dm_hitch_step(&g, 1.5, 9, 16, &s) == DM_HITCH_TAIL);
    assert(s.count == 3 && s.frame == 6 && s.peak_ms == 201);
    assert(!dm_hitch_step(&g, 2, 10, 16, &s));
    assert(dm_hitch_step(&g, 3, 11, 107, &s) == DM_HITCH_FIRST);
    assert(!dm_hitch_step(&g, 3.25, 12, 118, &s));
    assert(dm_hitch_step(&g, 0, 1, 104, &s) == DM_HITCH_FIRST);
    assert(!s.count && !s.frame);
}

static void storm(void) {
    dm_hitch_gate g = {0};
    dm_hitch_skips s;
    unsigned last[4] = {0}, emitted = 0, dropped = 0;
    // Original sample times arrive in a burst after delayed query reads.
    for (unsigned i = 0; i < 65536; ++i) {
        int slot = dm_hitch_step(&g, i / 1024.0, i+1, 810.0, &s);
        if (!slot) continue;
        assert(slot >= DM_HITCH_FIRST && slot <= DM_HITCH_CRITICAL);
        assert(!last[slot] || i + 1 - last[slot] >= 1024);
        last[slot] = i+1;
        ++emitted;
        dropped += s.count;
    }
    assert(emitted == 3 * 64);
    assert(emitted + dropped + g.skipped.count == 65536);
}

int main(void) {
    delayed_gpu();
    peak_and_reset();
    storm();
    puts("PASS: consecutive NVN and front hitches, bounded rate, peak identity and reset");
    return 0;
}
