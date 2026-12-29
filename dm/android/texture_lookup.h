#pragma once
#include <stdint.h>
#include <stddef.h>

// Positive serial -> image lookups only. The replay lock protects the
// generation and table. Never touch a stale pointer, even for a serial
// that has since been rebound. No views, layouts or samplers cached here.
enum { VT_LOOKUP_SLOTS = 256 };
typedef struct {
    uint64_t serial, gen;
    void *image;
} vt_lookup_entry;
typedef struct {
    vt_lookup_entry slot[VT_LOOKUP_SLOTS];
    uint64_t hits, misses;
} vt_lookup_cache;

static inline vt_lookup_entry *vt_lookup_at(vt_lookup_cache *c, uint64_t serial) {
    return &c->slot[(serial ^ (serial >> 8)) & (VT_LOOKUP_SLOTS - 1u)];
}
static inline void *vt_lookup_probe(vt_lookup_cache *c, uint64_t serial, uint64_t gen) {
    const vt_lookup_entry *e = vt_lookup_at(c, serial);
    if (serial && e->serial == serial && e->gen == gen) {
        c->hits++;
        return e->image;
    }
    c->misses++;
    return NULL;
}
static inline void vt_lookup_store(vt_lookup_cache *c, uint64_t serial, uint64_t gen, void *image) {
    if (serial && image) *vt_lookup_at(c, serial) = (vt_lookup_entry){serial, gen, image};
}

// One worker, at most one other pending (memory type, class) demand.
// All operations run under the heap mutex. The current key stays stable
// during allocation. The worker rechecks the live reserve before every
// block, including on return to an interrupted demand.
typedef struct { int current, pending; } vt_heap_demand;
static inline int vt_heap_request(vt_heap_demand *d, int key, int coalesce) {
    if (d->current < 0) { d->current = key; return 1; }
    if (coalesce && d->current != key && d->pending < 0) {
        d->pending = key;
        return 2;
    }
    return 0;
}
static inline void vt_heap_next(vt_heap_demand *d, int satisfied) {
    if (!satisfied && d->pending < 0) return;
    int prev = d->current;
    d->current = d->pending;
    d->pending = satisfied ? -1 : prev;
}
