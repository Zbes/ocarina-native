#include <assert.h>
#include <stdint.h>
#include <stdio.h>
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
    serial_lookup();
    trace();
    heap_reserve();
    puts("PASS: texture serial lookup, generation invalidation and bounded image heap demand");
    return 0;
}
