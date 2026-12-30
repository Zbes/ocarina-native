#pragma once
#include <stddef.h>
#include <stdint.h>
#include "wb_filter.h"

typedef struct { uintptr_t lo, hi; } rd_rng;

// FIFO entries publish seq, wf and wf_posts once before enqueue. No access
// to the lists that completion is retiring. A later possible hit includes
// all earlier ones because completion publishes sequences in FIFO order.
// Return -1 for the original full wait, 0 for a disjoint FIFO or the
// one-based index of the latest possible dependency. Only for independent,
// fully enumerated CPU accesses. Draw bindings can have indirect children.
static inline int source_wait_prefix(chunk *const *fifo, int count, const rd_rng *r, int n) {
    if (n < 1 || n > 2) return -1;
    for (int i = 0; i < n; ++i) if (!r[i].lo || r[i].hi <= r[i].lo) return -1;
    for (int f = count - 1; f >= 0; --f) {
        const chunk *c = fifo[f];
        if (!c->wf.ok || c->wf_posts) return -1;  // raw stores, saturated filter or untracked reports
        for (int i = 0; i < n; ++i)
            if (wbf_may(&c->wf, r[i].lo, r[i].hi)) return f + 1;
    }
    return 0;
}

// Cover the pitched slices and rows, including all gaps. Check the
// arithmetic before consulting the memory-pool bounds.
static inline int source_wait_span(uintptr_t base, size_t row_bytes, size_t row,
                                   size_t rows, size_t img, size_t nz, rd_rng *out) {
    if (!base || !rows || !nz || !row_bytes || row_bytes > UINTPTR_MAX - base) return 0;
    uintptr_t end = base + row_bytes;
    if (rows > 1 && row > (UINTPTR_MAX - end) / (rows - 1)) return 0;
    end += row * (rows - 1);
    if (nz > 1 && img > (UINTPTR_MAX - end) / (nz - 1)) return 0;
    *out = (rd_rng){base, end + img * (nz - 1)};
    return 1;
}
