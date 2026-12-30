#pragma once
#include <stdint.h>

// Byte indices for direct streams, element indices for converted attributes.
// The draw's offset into the returned copy is first - slice.first. The draw
// command and its vertex/instance IDs must never be changed by this policy.
typedef struct { uint64_t first, count; int partial; } vertex_slice;
static inline vertex_slice vertex_slice_plan(uint64_t total, uint64_t first, uint64_t last, int enabled) {
    // Slicing a quarter-buffer into several overlapping keys can cost more
    // than one shared copy. Reserve separate entries for sparse reads.
    if (enabled && first < last && last <= total && total >= 4096 &&
        last - first < total / 4)
        return (vertex_slice){first, last - first, 1};
    return (vertex_slice){0, total, 0};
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
enum { VERTEX_QUOTA_BYTES = 8u << 20, VERTEX_QUOTA_FILLS = 512 };
typedef struct { uint64_t frame, bytes; unsigned fills; } vertex_quota;
static inline int vertex_quota_take(vertex_quota *q, uint64_t frame, uint64_t bytes) {
    if (q->frame != frame) *q = (vertex_quota){frame, 0, 0};
    if (!bytes || bytes > VERTEX_QUOTA_BYTES - q->bytes || q->fills >= VERTEX_QUOTA_FILLS) return 0;
    q->bytes += bytes;
    q->fills++;
    return 1;
}
