#pragma once
#include <stddef.h>
#include <stdint.h>
#include "wb_filter.h"

typedef struct { uintptr_t lo, hi; } rd_rng;

// wbf_may normally gives up on a read covering more than 16 granules.
// Pitched copies and block-linear textures frequently exceed that. Probe
// successive granule-aligned bands with a fixed work limit. Any positive
// band, including a hash collision, keeps the dependency.
static inline int source_may(const wb_filter *wf, uintptr_t lo, uintptr_t hi) {
    if (!lo || hi <= lo || !wf->ok) return 1;
    uintptr_t first = lo >> WBF_SH, last = (hi - 1) >> WBF_SH;
    if (last - first >= 8 * WBF_SPAN) return 1;
    while (last - first >= WBF_SPAN) {
        uintptr_t cut = (first + WBF_SPAN) << WBF_SH;
        if (wbf_may(wf, lo, cut)) return 1;
        lo = cut;
        first += WBF_SPAN;
    }
    return wbf_may(wf, lo, hi);
}

// Include the 32-bit event and 16-byte report destinations in the
// immutable summary. Other side effects must stay on the full path.
static inline int source_post_add(wb_filter *wf, int kind, uintptr_t addr) {
    if (kind < 1 || kind > 4 || !addr) return 0;
    uintptr_t size = kind == 1 ? 4 : 16;
    if (addr > UINTPTR_MAX - size) return 0;
    wbf_add(wf, addr, addr + size);
    return wf->ok;
}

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
        if (!c->wf.ok || c->wf_posts == 1) return -1;  // raw stores, saturated filter or untracked reports
        for (int i = 0; i < n; ++i)
            if (source_may(&c->wf, r[i].lo, r[i].hi) ||
                (c->wf_posts == 2 && source_may(&c->post_filter, r[i].lo, r[i].hi))) return f + 1;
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
