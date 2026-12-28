// Single producer (g_bk), monotonically increasing byte cursors. The
// consumer releases space only after the driver finishes using the ring.
#pragma once
#include <stdatomic.h>
#include <stdint.h>

typedef struct {
    uint64_t released;
    int probed;
} rq_feed_cursor;

// A stale lower bound can only send us to the ordinary space wait. Refresh
// it only when a write would cross it. 'need' includes any wrap padding.
static inline int rq_feed_room(rq_feed_cursor *c, uint64_t need, const _Atomic uint64_t *read) {
    if (need > c->released)
        c->released = atomic_load_explicit(read, memory_order_acquire);
    return need <= c->released;
}

enum { RQ_BATCH = 64u << 10, RQ_EARLY = 16u << 10, RQ_FEED = 4u << 10 };

// The normal 16 KiB check stays live even when this one-shot probe finds
// a deep queue. Limit the additional wake to one per submitted chunk.
static inline int rq_feed_probe(rq_feed_cursor *c, uint64_t pending) {
    if (c->probed || pending < RQ_FEED || pending >= RQ_EARLY) return 0;
    c->probed = 1;
    return 1;
}
