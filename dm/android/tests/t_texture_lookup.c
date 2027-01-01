#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../texture_lookup.h"
#include "../texture_retention.h"

static void texture_retention(void) {
    const uint64_t mib = 1u << 20, age = 600;
    vt_keep_state s = {0};
    assert(!vt_keep_cap(0, 0, 1, 0) && !vt_keep_cap(3071, 0, 1, 0));
    assert(!vt_keep_cap(8192, 1, 1, 0) && !vt_keep_cap(8192, 2, 1, 0));
    assert(!vt_keep_cap(8192, 0, 0, 0) && !vt_keep_cap(8192, 0, 1, 1));
    assert(vt_keep_cap(3072, 0, 1, 0) == 16*mib && vt_keep_cap(4096, 0, 1, 0) == 32*mib);
    assert(!vt_keep_size((128u << 10) - 1) && vt_keep_size(128u << 10));
    assert(vt_keep_size(8*mib) && !vt_keep_size(8*mib + 1));

    vt_keep_begin(&s, 16*mib);
    assert(!vt_keep_defer(&s, 1, mib, 0, 5, age, age));
    vt_keep_drop(&s, 1, 600, 1);
    assert(!vt_keep_defer(&s, 1, mib, 600, 5, 1200, age)); // no return yet
    vt_keep_return(&s, 1, 599);
    vt_keep_return(&s, 1, 899);
    vt_keep_return(&s, 1, 899);
    assert(s.drops == 1 && s.returns == 1 && s.near_returns == 1);
    assert(!vt_keep_defer(&s, 1, mib, 898, 5, 1500, age)); // older incarnation
    assert(!vt_keep_defer(&s, 1, mib, 900, 5, 1499, age));
    assert(vt_keep_defer(&s, 1, mib, 900, 5, 1500, age));
    assert(!vt_keep_revisited(&s.watch[0], 1, 900, 5));
    assert(!vt_keep_revisited(&s.watch[0], 2, 1510, 5));
    assert(!vt_keep_revisited(&s.watch[0], 1, 1510, 6)); // changed
    assert(vt_keep_revisited(&s.watch[0], 1, 1510, 5));
    vt_keep_begin(&s, 16*mib);
    assert(vt_keep_defer(&s, 1, mib, 900, 5, 1799, age));
    vt_keep_begin(&s, 16*mib);
    assert(!vt_keep_defer(&s, 1, mib, 900, 5, 1800, age));
    vt_keep_drop(&s, 1, 1800, 1);
    vt_keep_return(&s, 1, 2100); // outside the extension window
    assert(s.returns == 2 && s.near_returns == 1);
    assert(!vt_keep_defer(&s, 1, mib, 2100, 5, 2700, age));

    for (unsigned i = 1; i <= 9; ++i) {
        vt_keep_drop(&s, i, 3000, 1);
        vt_keep_return(&s, i, 3001);
    }
    for (unsigned i = 1; i <= 9; ++i)
        assert(vt_keep_defer(&s, i, 8*mib, 3001, 1, 3601, age) == (i <= 2));
    assert(s.bytes == 16*mib && s.n == 2);
    vt_keep_begin(&s, 0); // low memory on the next scan
    assert(!vt_keep_defer(&s, 1, mib, 3001, 1, 3631, age) && !s.bytes && !s.n);
    vt_keep_begin(&s, 32*mib);
    for (unsigned i = 1; i <= 9; ++i)
        assert(vt_keep_defer(&s, i, mib, 3001, 1, 3661, age) == (i <= 8));
    assert(s.bytes == 8*mib && s.n == 8);
    vt_keep_begin(&s, 32*mib);
    vt_keep_drop(&s, 1, 3661, 0); // a forced eviction cancels eligibility
    vt_keep_drop(&s, 2 + VT_KEEP_SLOTS, 3661, 1); // collision
    assert(!vt_keep_defer(&s, 1, mib, 3001, 1, 3691, age));
    assert(!vt_keep_defer(&s, 2, mib, 3001, 1, 3691, age));
    assert(!vt_keep_defer(&s, 3, mib, UINT64_MAX, 1, 0, age));
    puts("PASS: texture age extensions require near returns and respect RAM, age and item limits");
}

static void adaptive_retention(void) {
    vt_keep_state s = {0};
    const uint64_t mib = UINT64_C(1) << 20;
    vt_keep_scan(&s, 599, 15153, 2523, 0, 1, 0, 1);
    assert(!s.cap && !s.adaptive); // no demonstrated need
    vt_keep_drop(&s, 1, 600, 1);
    assert(vt_keep_return(&s, 1, 700));
    assert(!vt_keep_return(&s, 1, 701));
    s.demand_bytes = mib;
    vt_keep_scan(&s, 1000, 12288, 2939, 0, 1, 0, 1);
    assert(!s.cap && !s.adaptive);
    vt_keep_scan(&s, 1000, 15153, 2939, 0, 1, 0, 0);
    assert(!s.cap && !s.adaptive); // Saver or explicit retention override
    vt_keep_scan(&s, 1000, 15153, 8192, 0, 1, 0, 0);
    assert(s.cap == 32*mib && !s.adaptive);
    vt_keep_scan(&s, 1300, 15153, 2523, 0, 1, 0, 1);
    assert(s.cap == 8*mib && s.adaptive);
    assert(!vt_keep_defer(&s, 2, 2*mib, 700, 13, 1300, 600)); // size mismatch
    assert(!vt_keep_defer(&s, 2, mib, 610, 13, 1300, 600)); // trial expired
    assert(vt_keep_defer(&s, 2, mib, 611, 13, 1300, 600));
    assert(vt_keep_defer(&s, 3, mib, 700, 20, 1300, 600));
    assert(!vt_keep_defer(&s, 4, mib, 700, 20, 1300, 600)); // two trials
    assert(s.watch[0].trial && !vt_keep_revisited(&s.watch[0], 2, 1301, 14));
    assert(vt_keep_defer(&s, 1, 6*mib, 700, 7, 1300, 600));
    assert(!s.watch[2].trial && s.trial_bytes == 2*mib && s.bytes == s.cap);
    s.demand_bytes = 2*mib;
    vt_keep_scan(&s, 1301, 15153, 2400, 0, 1, 0, 1);
    assert(s.cap == 8*mib && s.n == 0 && s.trials == 0);
    assert(vt_keep_defer(&s, 3, 2*mib, 700, 20, 1301, 600));
    assert(!vt_keep_defer(&s, 4, 2*mib, 700, 20, 1301, 600)); // quarter cap
    vt_keep_scan(&s, 1302, 15153, 2367, 0, 1, 0, 1);
    assert(!s.cap && !s.adaptive && !s.trials && !s.bytes);
    vt_keep_scan(&s, 1303, 15153, 2400, 0, 1, 0, 1);
    assert(!s.cap); // below re-entry threshold
    vt_keep_scan(&s, 1330, 15153, 2939, 0, 1, 0, 1);
    assert(s.cap == 16*mib);
    vt_keep_scan(&s, 1360, 15153, 2700, 0, 1, 0, 1);
    assert(s.cap == 16*mib);
    vt_keep_scan(&s, 1390, 15153, 3930, 0, 1, 0, 1);
    assert(s.cap == 32*mib);
    vt_keep_scan(&s, 1420, 15153, 5789, 0, 1, 0, 1);
    assert(s.cap == 48*mib && s.adaptive);
    vt_keep_scan(&s, 1450, 15153, 5789, 1, 1, 0, 1);
    assert(!s.cap && !s.adaptive);
    vt_keep_scan(&s, 1480, 15153, 5789, 0, 0, 0, 1);
    assert(!s.cap);
    vt_keep_scan(&s, 1510, 15153, 5789, 0, 1, 1, 1);
    assert(!s.cap);
    vt_keep_scan(&s, 1540, 15153, 0, 0, 1, 0, 1);
    assert(!s.cap);
    vt_keep_scan(&s, 1600, 15153, 2939, 0, 1, 0, 1);
    assert(!s.cap && !s.adaptive); // no indefinite demand
    puts("PASS: adaptive texture retention, short same-size trials, hysteresis and pressure cutoff");
}

static void long_retention(void) {
    const uint64_t mib = UINT64_C(1) << 20;
    const uint64_t last = 765, age = 600;
    assert(vt_long_class(34*mib, 0, 1, 1) == VT_LONG_PREPARED);
    assert(vt_long_class(40*mib, 0, 1, 0) == VT_LONG_ARRAY);
    assert(vt_long_class(12*mib, 8000000, 0, 0) == VT_LONG_SLOW);
    assert(!vt_long_class(12*mib, 7999999, 0, 0));
    assert(!vt_long_class(8*mib, 8000000, 1, 1));
    assert(vt_long_limit() == 48*mib || vt_long_class(56*mib, 8000000, 1, 1) == VT_LONG_PREPARED);
    assert(!vt_long_class(vt_long_limit()+1, 8000000, 1, 1));
    assert(!vt_long_enabled(12288, 8192, 0, 1, 0, 0));
    assert(!vt_long_enabled(15153, 8192, 0, 1, 1, 1));
    assert(!vt_long_enabled(15153, 8192, 0, 0, 0, 1));
    assert(!vt_long_enabled(15153, 8192, 1, 1, 0, 1));
    assert(!vt_long_enabled(15153, 8192, 2, 1, 0, 1));
    assert(!vt_long_enabled(15153, 0, 0, 1, 0, 1));
    assert(!vt_long_enabled(15153, 2175, 0, 1, 0, 1));
    assert(vt_long_enabled(15153, 2176, 0, 1, 0, 1));
    assert(!vt_long_enabled(15153, 2303, 0, 1, 0, 0));
    assert(vt_long_enabled(15153, 2304, 0, 1, 0, 0));
    // Across a long gap the normal cap may be zero, even after a return.
    // Rebuild the selection each sweep, with no draw to refresh last.
    const unsigned avail[] = {2838, 2884, 3002, 2313, 2291, 2522, 2353, 2388};
    int held = 0;
    for (uint64_t now = last + age; now < 3227; now += 30) {
        unsigned free_mib = avail[((now - last - age) / 300) % 8];
        assert(vt_long_enabled(15153, free_mib, 0, 1, 0, held));
        vt_long_selection s = {0};
        assert(vt_long_offer(&s, VT_LONG_SLOW, 1, 12*mib, last, now, age) == 0);
        assert(vt_long_offer(&s, VT_LONG_ARRAY, held, 40*mib, last, now, age) == 1);
        assert(vt_long_offer(&s, VT_LONG_PREPARED, held, 34*mib, last, now, age) == 0);
        assert(vt_long_offer(&s, VT_LONG_ARRAY, 0, 38*mib, last, now, age) < 0);
        held = 1;
    }
    vt_long_selection s = {0};
    assert(vt_long_offer(&s, VT_LONG_PREPARED, 1, 34*mib, last, last-1, age) < 0);
    assert(vt_long_offer(&s, VT_LONG_PREPARED, 1, 34*mib, last, last+age-1, age) < 0);
    assert(vt_long_offer(&s, VT_LONG_PREPARED, 1, 34*mib, last, last+VT_LONG_IDLE, age) < 0);
    assert(vt_long_offer(&s, VT_LONG_PREPARED, 1, 34*mib, last, last+VT_LONG_IDLE-1, age) == 0);
    puts("PASS: large upload reuse, bounded priority, long idle gap, expiry and pressure release");
}

static void long_grace(void) {
    const uint64_t mib = UINT64_C(1) << 20, total = 15153;
    unsigned drop = VT_LONG_DROP_NONE;
    // Failing only the available entry/keep test above the floor defers.
    assert(vt_long_eligibility(total, 2304, 0, 1, 0, 0, 1, &drop) == 1);
    assert(vt_long_eligibility(total, 2200, 0, 1, 0, 0, 1, &drop) == 0 &&
           drop == VT_LONG_DROP_AVAIL_ENTRY);
    assert(vt_long_eligibility(total, 2048, 0, 1, 0, 0, 1, &drop) == 0);
    assert(vt_long_eligibility(total, 2200, 0, 1, 0, 1, 1, &drop) == 1); // keep line
    assert(vt_long_eligibility(total, 2100, 0, 1, 0, 1, 1, &drop) == 0 &&
           drop == VT_LONG_DROP_AVAIL_EXIT);
    // Hard floor and critical evict at once, grace or not.
    assert(vt_long_eligibility(total, 2047, 0, 1, 0, 1, 1, &drop) == -1 &&
           drop == VT_LONG_DROP_HARD_FLOOR);
    assert(vt_long_eligibility(total, 2047, 1, 1, 0, 0, 1, &drop) == -1 &&
           drop == VT_LONG_DROP_HARD_FLOOR);
    assert(vt_long_eligibility(total, 8192, 2, 1, 0, 1, 1, &drop) == -1 &&
           drop == VT_LONG_DROP_CRITICAL);
    // Low pressure from hysteresis alone: available at the entry line wins.
    assert(vt_long_eligibility(total, 2304, 1, 1, 0, 0, 1, &drop) == 1);
    assert(vt_long_eligibility(total, 2400, 1, 1, 0, 1, 1, &drop) == 1);
    assert(vt_long_eligibility(total, 2200, 1, 1, 0, 1, 1, &drop) == 0 &&
           drop == VT_LONG_DROP_AVAIL_EXIT);
    // Grace off restores the old thresholds exactly.
    assert(vt_long_eligibility(total, 2200, 0, 1, 0, 0, 0, &drop) == -1 &&
           drop == VT_LONG_DROP_AVAIL_ENTRY);
    assert(vt_long_eligibility(total, 2400, 1, 1, 0, 1, 0, &drop) == -1 &&
           drop == VT_LONG_DROP_PRESSURE);
    assert(vt_long_eligibility(total, 8192, 0, 0, 0, 1, 1, &drop) == -1 &&
           drop == VT_LONG_DROP_DISABLED);
    assert(vt_long_eligibility(total, 8192, 0, 1, 1, 1, 1, &drop) == -1 &&
           drop == VT_LONG_DROP_DISABLED);
    assert(vt_long_eligibility(12288, 8192, 0, 1, 0, 1, 1, &drop) == -1 &&
           drop == VT_LONG_DROP_DISABLED);
    assert(!strcmp(vt_long_drop_name(VT_LONG_DROP_TOTAL_CAP), "total_cap"));
    assert(!strcmp(vt_long_drop_name(999), "none"));
    setenv("DM_VK_IMAGE_RETAIN_GRACE", "0", 1);
    assert(!vt_long_grace_on());
    setenv("DM_VK_IMAGE_RETAIN_GRACE", "1", 1);
    assert(vt_long_grace_on());
    unsetenv("DM_VK_IMAGE_RETAIN_GRACE");
    assert(vt_long_grace_on());

    // Once per hold, never renewed: recovery spends it, expiry ends it.
    uint64_t until = 0;
    int used = 0;
    drop = VT_LONG_DROP_AVAIL_ENTRY;
    assert(vt_long_grace_defer(&until, &used, 1000, &drop) && until == 1300 && used);
    assert(vt_long_grace_defer(&until, &used, 1299, &drop) && until == 1300);
    until = 0;   // available recovered: a normal hold, grace spent
    assert(!vt_long_grace_defer(&until, &used, 1400, &drop) &&
           drop == VT_LONG_DROP_AVAIL_ENTRY);
    used = 0;    // a hit ended the hold; the next hold gets its own grace
    assert(vt_long_grace_defer(&until, &used, 2000, &drop) && until == 2300);
    assert(!vt_long_grace_defer(&until, &used, 2300, &drop) &&
           drop == VT_LONG_DROP_GRACE_EXPIRED && !until);
    assert(!vt_long_grace_defer(&until, &used, 2301, &drop)); // no renewal

    // Grace bytes count toward the same two slots and 96 MiB total.
    vt_long_selection s = {0};
    assert(vt_long_offer_drop(&s, VT_LONG_PREPARED, 1, 48*mib, 0, 600, 600, &drop) == 0);
    assert(vt_long_offer_drop(&s, VT_LONG_ARRAY, 1, 48*mib, 0, 600, 600, &drop) == 1);
    assert(s.slot_bytes[0] + s.slot_bytes[1] == VT_LONG_TOTAL);
    assert(vt_long_offer_drop(&s, VT_LONG_SLOW, 1, 12*mib, 0, 600, 600, &drop) < 0 &&
           drop == VT_LONG_DROP_PRIORITY);
    vt_long_selection t = {0};
    assert(vt_long_offer_drop(&t, VT_LONG_PREPARED, 1, 64*mib, 0, 600, 600, &drop) == 0 ||
           vt_long_limit() == 48*mib);
    if (vt_long_limit() > 48*mib) {
        assert(vt_long_offer_drop(&t, VT_LONG_ARRAY, 1, 40*mib, 0, 600, 600, &drop) < 0 &&
               drop == VT_LONG_DROP_TOTAL_CAP);
        assert(vt_long_offer_drop(&t, VT_LONG_ARRAY, 1, 32*mib, 0, 600, 600, &drop) == 1);
    }
    vt_long_selection u = {0};
    assert(vt_long_offer_drop(&u, VT_LONG_ARRAY, 1, 40*mib, 0, VT_LONG_IDLE, 600, &drop) < 0 &&
           drop == VT_LONG_DROP_IDLE);
    puts("PASS: available-memory grace defers once per hold, hard floor and critical evict, grace bytes share the 96 MiB total");
}

static void serial_lookup(void) {
    vt_lookup_cache c = {0};
    int image[3] = {0};
    const uint64_t a = 1, b = (UINT64_C(1) << 32) | a;
    assert(vt_lookup_at(&c, a) == vt_lookup_at(&c, b));
    assert(!vt_lookup_probe(&c, a, 1));
    vt_lookup_store(&c, a, 1, NULL);
    assert(!vt_lookup_probe(&c, a, 1));
    vt_lookup_store(&c, a, 1, &image[0]);
    assert(vt_lookup_probe(&c, a, 1) == &image[0]);
    assert(!vt_lookup_probe(&c, b, 1));     // same slot, high bits differ
    vt_lookup_store(&c, b, 1, &image[1]);
    assert(!vt_lookup_probe(&c, a, 1));
    assert(vt_lookup_probe(&c, b, 1) == &image[1]);
    assert(!vt_lookup_probe(&c, b, 2));     // eviction or replacement
    vt_lookup_store(&c, b, 2, &image[2]);
    assert(vt_lookup_probe(&c, b, 2) == &image[2]);
    assert(c.hits == 3 && c.misses == 5);
}

static void trace(void) {
    vt_lookup_cache c = {0};
    int images[2][512] = {{0}};
    void *table[512] = {0};
    uint64_t gen = 1;
    unsigned probes = 0;
    for (unsigned i = 0; i < 16384; ++i) {
        unsigned k = (i * 7u / 64u) & 511u;
        if (!(i % 97) && table[k]) { table[k] = NULL; ++gen; }
        if (!(i % 503)) ++gen;
        uint64_t serial = k + 1u;
        void *found = vt_lookup_probe(&c, serial, gen);
        if (!found) {
            ++probes;
            found = table[k];
            vt_lookup_store(&c, serial, gen, found);
        }
        assert(found == table[k]);
        if (!found) table[k] = &images[gen & 1][k];
    }
    assert(c.hits + c.misses == 16384 && c.misses == probes);
    assert(probes < 4096);
}

static void heap_reserve(void) {
    vt_heap_demand d = {-1, -1};
    assert(vt_heap_request(&d, 0, 1) == 1);
    assert(vt_heap_request(&d, 0, 1) == 0);
    assert(vt_heap_request(&d, 1, 0) == 0); // pressure or disabled
    assert(vt_heap_request(&d, 1, 1) == 2);
    assert(vt_heap_request(&d, 1, 1) == 0);
    assert(vt_heap_request(&d, 63, 1) == 0); // bounded
    assert(d.current == 0 && d.pending == 1);
    unsigned made[2] = {0};
    for (unsigned step = 0; d.current >= 0; ++step) {
        assert(step < 6 && d.current < 2);
        int full = made[d.current] >= 2;
        if (!full) {
            assert(d.current == (int)(step & 1));
            ++made[d.current];
        }
        vt_heap_next(&d, full);
    }
    assert(made[0] == 2 && made[1] == 2 && d.pending < 0);
    assert(vt_heap_request(&d, 63, 0) == 1);
    vt_heap_next(&d, 0);
    assert(d.current == 63 && d.pending < 0);
    vt_heap_next(&d, 1);
    assert(d.current < 0 && d.pending < 0);
}

int main(void) {
    texture_retention();
    adaptive_retention();
    long_retention();
    long_grace();
    serial_lookup();
    trace();
    heap_reserve();
    puts("PASS: texture serial lookup, generation invalidation and bounded image heap demand");
    return 0;
}
