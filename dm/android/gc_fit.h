// Geometry heap, owned by the replay thread. These hints describe free
// ranges only. No cached GPU addresses, source bytes or dirty stamps.
#pragma once
#include "img_heap.h"

typedef struct {
    uint64_t miss, from;  // no fit at or above miss, winner known from 'from' up to its capacity
    int slot;
} gc_fit_hint;
typedef struct {
    uint64_t requests, scans, ranges, reused, skipped, exact;
} gc_fit_counts;

// At fixed alignment a larger request can only remove candidates. The
// previous winner still wins if it fits, including ih_best's first tie.
static inline int gc_fit_probe(const ih_list *l, gc_fit_hint *h, uint64_t n,
                               uint64_t *left, gc_fit_counts *counts) {
    if (n > l->free || (h->miss && n >= h->miss)) {
        counts->skipped++;
        *left = 0;
        return -1;
    }
    if (h->from && n >= h->from) {
        ih_range r = l->r[h->slot];
        if (n <= r.size && ih_up(r.off, 256) - r.off <= r.size - n) {
            counts->reused++;
            *left = r.size - n;
            return h->slot;
        }
    }
    counts->scans++;
    counts->ranges += l->n;
    int i = ih_best(l, n, 256, left);
    if (i < 0) h->miss = n;
    else { h->from = n; h->slot = i; }
    return i;
}

static inline uint64_t gc_fit_take(ih_list *l, gc_fit_hint *h, int i, uint64_t n) {
    h->from = 0;  // slot numbers may shift. Taking space cannot undo a miss.
    return ih_take(l, i, n, 256);
}

static inline int gc_fit_put(ih_list *l, gc_fit_hint *h, uint64_t off, uint64_t n) {
    *h = (gc_fit_hint){0};  // both hints expire when a range can grow or coalesce
    return ih_put(l, off, n);
}
