#include <assert.h>
#include <stdio.h>
#include "../gc_fit.h"

static uint32_t rng = 19;
static uint32_t next_random(void) {
    rng = rng * 1664525u + 1013904223u;
    return rng >> 8;
}

static int compare_probe(ih_list *l, gc_fit_hint *hint, uint64_t n, gc_fit_counts *counts) {
    uint64_t left = 0, ref_left = 0;
    int expected = ih_best(l, n, 256, &ref_left);
    int i = gc_fit_probe(l, hint, n, &left, counts);
    assert(i == expected && left == ref_left);
    return i;
}

// Repeated requests to a fragmented block while another block wins.
// Releasing a gap must restore the larger fit and shift the cached slot.
static void fragmented(void) {
    ih_list l;
    gc_fit_counts c = {0};
    gc_fit_hint h = {0};
    assert(ih_init(&l, 256 * 1024));
    assert(gc_fit_take(&l, &h, 0, l.size) == 0);
    for (unsigned i = 0; i < 256; ++i) assert(gc_fit_put(&l, &h, 1024 * i, 768));
    for (unsigned i = 0; i < 4096; ++i) {
        assert(compare_probe(&l, &h, 256, &c) == 0);
        assert(compare_probe(&l, &h, 768, &c) == 0);
        assert(compare_probe(&l, &h, 1024, &c) == -1);
    }
    assert(c.scans == 2 && c.reused == 8191 && c.skipped == 4095);
    assert(gc_fit_put(&l, &h, 768, 256));
    assert(compare_probe(&l, &h, 1024, &c) == 0);
    assert(compare_probe(&l, &h, 256, &c) == 1);
    assert(gc_fit_take(&l, &h, 1, 768) == 2048);
    assert(compare_probe(&l, &h, 768, &c) == 1);
    assert(l.r[1].off == 3072);
    ih_done(&l);
}

// Exercise returns, ties, full/empty heaps and unaligned tails. The reference
// scans every block even when an earlier exact fit would end the search.
static void randomized(unsigned unit) {
    enum { blocks = 8, max_live = 1024 };
    struct span { unsigned b; uint64_t off, n; } live[max_live];
    unsigned used = 0;
    gc_fit_counts c = {0};
    gc_fit_hint h[blocks] = {0};
    ih_list l[blocks];
    uint64_t reference_ranges = 0;
    for (unsigned b = 0; b < blocks; ++b) assert(ih_init(&l[b], 64 * 1024));
    for (unsigned it = 0; it < 50000; ++it) {
        if (used && (used == max_live || next_random() % 100 < 44)) {
            unsigned pos = next_random() % used;
            struct span s = live[pos];
            assert(gc_fit_put(&l[s.b], &h[s.b], s.off, s.n));
            live[pos] = live[--used];
            continue;
        }
        uint64_t n = (1 + next_random() % (8192 / unit)) * unit;
        unsigned limit = blocks - ((it / 200) % 2);
        unsigned winner = blocks, expected = blocks;
        uint64_t best = UINT64_MAX, reference = UINT64_MAX;
        int slot = -1, expected_slot = -1;
        for (unsigned b = 0; b < limit; ++b) {
            uint64_t left;
            reference_ranges += l[b].n;
            int k = ih_best(&l[b], n, 256, &left);
            if (k >= 0 && left < reference) {
                reference = left; expected = b; expected_slot = k;
            }
            if (!best) continue;
            int i = gc_fit_probe(&l[b], &h[b], n, &left, &c);
            if (i >= 0 && left < best) { best = left; winner = b; slot = i; }
        }
        assert(winner == expected && slot == expected_slot && best == reference);
        if (slot < 0) continue;
        uint64_t offset = ih_up(l[winner].r[slot].off, 256);
        assert(gc_fit_take(&l[winner], &h[winner], slot, n) == offset);
        live[used++] = (struct span){winner, offset, n};
    }
    assert(c.ranges < reference_ranges);
    printf("geometry unit=%u searched=%llu reference=%llu\n", unit,
           (unsigned long long)c.ranges, (unsigned long long)reference_ranges);
    while (used) {
        struct span s = live[--used];
        assert(gc_fit_put(&l[s.b], &h[s.b], s.off, s.n));
    }
    for (unsigned b = 0; b < blocks; ++b) {
        assert(compare_probe(&l[b], &h[b], l[b].size, &c) == 0);
        ih_done(&l[b]);
    }
    assert(c.reused && c.skipped && c.scans);
}

int main(void) {
    fragmented();
    randomized(256);
    randomized(1);
    puts("PASS: geometry best fit, exact ties, fragmented reuse, coalescing, drain and alignment");
    return 0;
}
