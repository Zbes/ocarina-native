#pragma once
#include <stdint.h>

// Byte indices for direct streams, element indices for converted attributes.
// The draw's offset into the returned copy is first - slice.first. The draw
// command and its vertex/instance IDs must never be changed by this policy.
typedef struct { uint64_t first, count; int partial; } vertex_slice;
enum { VERTEX_QUOTA_BYTES = 8u << 20, VERTEX_QUOTA_FILLS = 512 };

// Nearby draws often vary only at the ends. Use the same key for these
// ranges so they can survive the dirty watch and share a kept copy.
// The quantum is in source bytes (raw) or elements (converted), rounded
// down to a power of two. Never include another buffer or shift draw IDs.
static inline vertex_slice vertex_slice_units(uint64_t total, uint64_t first, uint64_t last,
                                               int enabled, uint64_t stride, unsigned output) {
    // Slicing a quarter-buffer into several overlapping keys can cost more
    // than one shared copy. Reserve separate entries for sparse reads.
    if (!enabled || !stride || !output || first >= last || last > total ||
        total < 4096 || last - first >= total / 4)
        return (vertex_slice){0, total, 0};
    uint64_t n = last - first;
    vertex_slice exact = { first, n, 1 };
    // At most 1/8 extra per end; cap each fringe at one 4 KiB page
    // of input and of output. Tiny draws retain their original bounds.
    uint64_t step = stride > output ? stride : output;
    if (n < 8 || step > 2048) return exact;
    uint64_t quantum = 4096 / step;
    if (quantum > n / 8) quantum = n / 8;
    if (quantum < 2) return exact;
    uint64_t mask = (1u << (31 - __builtin_clz((unsigned)quantum))) - 1u;
    uint64_t lo = first & ~mask, pad = (0ull - last) & mask;
    uint64_t hi = pad > total - last ? total : last + pad;
    if (hi - lo > total / 4 || hi - lo > VERTEX_QUOTA_BYTES / output) return exact;
    return (vertex_slice){lo, hi - lo, 1};
}
static inline vertex_slice vertex_slice_plan(uint64_t total, uint64_t first, uint64_t last, int enabled) {
    return vertex_slice_units(total, first, last, enabled, 1, 1);
}

// Dirty tracking and the cache key must cover the last attribute's last byte.
// Include the leading attribute offset at each element, but not any padding
// beyond the final read. Check the span before doing either multiplication.
static inline int vertex_slice_source(vertex_slice s, uint64_t total, uint64_t stride, uint64_t end,
                                      uint64_t *offset, uint64_t *size) {
    if (!s.count || !end || end > total) return 0;
    if (!stride) {
        if (s.first || s.count != 1) return 0;
    } else {
        uint64_t max_index = (total - end) / stride;
        if (s.first > max_index || s.count - 1 > max_index - s.first) return 0;
    }
    *offset = s.first * stride;
    *size = s.partial ? (s.count - 1) * stride + end : total;
    return 1;
}

// Charge only attempts to promote unchanged geometry, never hits or the
// arena copy required for a draw. One maximum-size entry must always fit.
typedef struct { uint64_t frame, bytes; unsigned fills; } vertex_quota;
static inline int vertex_quota_take(vertex_quota *q, uint64_t frame, uint64_t bytes) {
    if (q->frame != frame) *q = (vertex_quota){frame, 0, 0};
    if (!bytes || bytes > VERTEX_QUOTA_BYTES - q->bytes || q->fills >= VERTEX_QUOTA_FILLS) return 0;
    q->bytes += bytes;
    q->fills++;
    return 1;
}
