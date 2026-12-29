#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../texture_lookup.h"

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
    serial_lookup();
    trace();
    heap_reserve();
    puts("PASS: texture serial lookup, generation invalidation and bounded image heap demand");
    return 0;
}
