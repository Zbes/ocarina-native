// One helper for large block-linear uploads and one optional helper for
// bursts of many small array layers or streamed mip chains. Only the CPU copy
// and block decompression are shared. Replay owns all buffers, guest synchronization and
// the Vulkan commands on either side of the copy.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../gfx/tex/nvn_deswizzle.h"
#include "texture_scene.h"

typedef void (*up_bc_decode_fn)(int, const uint8_t *, size_t, uint32_t, uint32_t, uint8_t *, size_t, int);
typedef struct {
    up_bc_decode_fn decode;
    uint8_t *dst;
    uint32_t width, height;
    int conv, px;
} up_bc;
enum { UP_MIP_LIMIT = 16, UP_SERIAL_BYTES = 512 * 1024,
       UP_CHAIN_MIN = 192 * 1024, UP_CHAIN_MAX = 768 * 1024 };
// One group contains complete layers, packed mip-major, in its own slice.
// The caller owns the mappings until the GPU finishes with all the groups.
enum { UP_GROUP_MAX = 4 };
typedef struct {
    uint8_t *dst;
    size_t bytes;
    uint32_t first, count;
} up_layer_group;

typedef struct {
    nvn_row_layout rows[UP_MIP_LIMIT];
    size_t offset[UP_MIP_LIMIT], stride[UP_MIP_LIMIT];
    uint32_t levels, layers, prepared_layers, prepared_groups;
    size_t src_stride;
    const up_layer_group *group;
    int tail_first;
} up_array_plan;

// Replay owns this budget. Only borrow the array helper when many medium
// chains arrive in one present. Stop offering batches it cannot reach in
// time, and back off after a long join. No helper is started for this path.
typedef struct { uint64_t frame; unsigned chains, misses, skip; } up_chain_budget;
static inline int up_chain_permit(up_chain_budget *b, uint64_t frame) {
    if (frame != b->frame) *b = (up_chain_budget){.frame=frame};
    if (b->chains < 12) { ++b->chains; return 0; }
    if (b->skip) { --b->skip; return 0; }
    return 1;
}
static inline int up_chain_feedback(up_chain_budget *b, uint64_t second_bytes, uint64_t join_ns) {
    b->misses = second_bytes ? 0 : b->misses + 1;
    if (b->misses < 4 && join_ns < 150000) return 0;
    b->misses = 0;
    b->skip = 16;
    return 1;
}

// A contiguous upload may contain mip chains wider than the small-chain
// path. Publish one immutable schedule per upload and join only once.
typedef struct {
    uint32_t step[UP_MIP_LIMIT], end[UP_MIP_LIMIT], tail;
} up_mip_grid;
typedef struct {
    nvn_row_layout layout;
    const void *src;
    void *dst;
    size_t pitch;
    size_t src_stride, dst_stride;
    uint32_t step, count, per_layer, lanes;
    up_bc bc;
    const up_array_plan *array;
    const up_mip_grid *grid;
    _Atomic uint32_t next;
    uint64_t helper_bytes, burst_bytes;
    int helper_error;
    int share_chain, chain_offered, split_tail, relief, relief_ok;
} up_stripes;

typedef struct {
    uint64_t jobs, bytes, helper_bytes, wait_ns, bc_jobs, layout_hits;
    uint64_t array_jobs, array_bytes, burst_bytes;
    uint64_t wide_jobs, single_jobs, single_bytes, single_helper_bytes;
    uint64_t burst_plans, tail_first, burst_join_ns;
    uint64_t bulk_arrays, bulk_tickets, bulk_join_ns, spread_arrays, spread_bytes;
    uint64_t chain_offers, chain_second, chain_backoff, chain_split, chain_relief;
    uint64_t grid_jobs, grid_bytes, grid_help, grid_wait_ns, grid_tickets;
} up_strip_stats;

// A streamed group often repeats the same shape across textures. A serial
// deswizzle used to walk the full mip chain several times for every level.
// Keep only geometry, never the source pointer, texture bytes or page state.
// Reuse requires a full descriptor match, including sparse and packaged layout.
typedef struct {
    nvn_texdesc key;
    up_array_plan plan;  // row geometry shared with the validated single-chain plan
    unsigned valid;
    size_t total;
} up_row_cache;

static up_row_cache *up_rows_for(const nvn_texdesc *d) {
    static _Thread_local up_row_cache cache[8];
    uint32_t hash = (d->width * 2654435761u) ^ (d->height * 2246822519u) ^ ((uint32_t)d->format * 3266489917u);
    up_row_cache *c = &cache[hash >> 29];
    if (!c->valid || memcmp(&c->key, d, sizeof *d)) {
        c->valid = 0;
        c->total = 0;
        c->plan.layers = 0;
        memcpy(&c->key, d, sizeof *d);
    }
    return c;
}

static int up_strip_prepare(const nvn_texdesc *d, unsigned l, unsigned layer,
                            nvn_row_layout *out, up_strip_stats *stats) {
    if (layer || d->target != 1 || l >= UP_MIP_LIMIT) return nvn_prepare_rows(d, l, layer, out);
    up_row_cache *c = up_rows_for(d);
    unsigned bit = 1u << l;
    if (c->valid & bit) {
        *out = c->plan.rows[l];
        stats->layout_hits++;
        return 0;
    }
    if (nvn_prepare_rows(d, l, layer, out)) return -1;
    c->plan.rows[l] = *out;
    c->valid |= bit;
    return 0;
}

// For small, unconverted tiled 2D chains, use the decoder's
// own pitches for both staging and copying, with one key comparison for the
// whole chain. Snapshot geometry before staging can call back into replay.
static size_t up_small_mips(const nvn_texdesc *d, nvn_row_layout *rows,
                            int enabled, up_strip_stats *stats) {
    if (!enabled || !nvn_gob_switch2 || d->target != 1 || d->levels < 2 ||
        d->levels > UP_MIP_LIMIT || !d->width || !d->height) return 0;
    up_row_cache *c = up_rows_for(d);
    if (c->total) {
        stats->layout_hits += d->levels;
    } else {
        size_t total = 0;
        unsigned hits = 0;
        for (unsigned l = 0; l < d->levels; l++) {
            nvn_row_layout *r = &c->plan.rows[l];
            if (c->valid & (1u << l)) hits++;
            else {
                if (nvn_prepare_rows(d, l, 0, r)) return 0;
                c->valid |= 1u << l;
            }
            uint64_t n = (uint64_t)r->row_bytes * r->rows;
            if (r->slices != 1 || !n || n >= UP_SERIAL_BYTES - total) return 0;
            total += (size_t)n;
        }
        c->total = total;
        stats->layout_hits += hits;
    }
    memcpy(rows, c->plan.rows, d->levels * sizeof *rows);
    return c->total;
}

static uint64_t up_strip_clock(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}
static pthread_mutex_t up_strip_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t up_strip_work = PTHREAD_COND_INITIALIZER;
static pthread_cond_t up_burst_work = PTHREAD_COND_INITIALIZER;
static pthread_cond_t up_strip_done = PTHREAD_COND_INITIALIZER;
static up_stripes *up_strip_pending;
static up_stripes *up_burst_pending;
static int up_burst_started;
static int up_strip_busy, up_strip_running, up_strip_started;

// Init and replay send an offset in the pool file, never a pointer to a texture
// or a guest page. Only a complete span inside one live piece qualifies.
// Keep requests page-aligned and wholly inside the source, including on
// devices with 16 KiB pages.
#include "pool_fileback.h"
enum { UP_HINT_LIMIT = 128u << 10, UP_HINT_MIN = 32u << 10, UP_HINT_PER_FRAME = 4 };
typedef struct {
    void (*issue)(int, uint64_t, size_t);
    int fd;
    uint64_t offset;
    size_t bytes;
} up_file_hint;

static inline int up_hint_span(const fb_piece *p, uintptr_t addr, uint64_t size, size_t page, up_file_hint *h) {
    if (!page || (page & (page - 1)) || page > UP_HINT_MIN || !addr ||
        size < UP_HINT_MIN || addr < p->lo || addr >= p->hi || size > p->hi - addr) return 0;
    uint64_t delta = addr - p->lo;
    if (p->off > INT64_MAX || delta > INT64_MAX - p->off) return 0;
    uint64_t off = p->off + delta;
    size_t skip = (size_t)(0 - off) & (page - 1);
    size_t n = (size - skip > UP_HINT_LIMIT ? UP_HINT_LIMIT : (size_t)size - skip) & ~(page - 1);
    if (!n || n + skip > INT64_MAX - off) return 0;
    h->offset = off + skip;
    h->bytes = n;
    return 1;
}

typedef struct { uint64_t frame, until; unsigned attempts; } up_hint_budget;

static inline void up_hint_fault(up_hint_budget *b, uint64_t frame) {
    b->until = frame + 120;
}
static inline int up_hint_permit(up_hint_budget *b, uint64_t frame) {
    if (frame >= b->until) return 0;
    if (b->frame != frame) { b->frame = frame; b->attempts = 0; }
    if (b->attempts >= UP_HINT_PER_FRAME) return 0;
    b->attempts++;
    return 1;
}

// Keep observing large copies after the verbose slow-upload log is full.
// Replay owns both budgets. Probing never consumes a file advice ticket.
enum { UP_SLOW_LOG_LIMIT = 80, UP_WATCH_MIN = 128u << 10,
       UP_WATCH_LARGE = 1u << 20, UP_WATCH_MAX = 8, UP_WATCH_RESERVED = 2 };
typedef struct { uint64_t frame; unsigned attempts; } up_watch_budget;
typedef struct { unsigned probes, slow, faults, rearms; } up_watch_stats;

static inline int up_watch_permit(up_watch_budget *b, uint64_t frame, uint64_t bytes) {
    if (bytes < UP_WATCH_MIN) return 0;
    if (b->frame != frame) { b->frame = frame; b->attempts = 0; }
    unsigned limit = bytes >= UP_WATCH_LARGE ? UP_WATCH_MAX : UP_WATCH_MAX - UP_WATCH_RESERVED;
    if (b->attempts >= limit) return 0;
    b->attempts++;
    return 1;
}

// Only completed slow samples reach this point. A faulting upload counts
// once regardless of the number of page faults. Refreshing a live window
// is distinct from opening an expired one, and preserves the per-frame cap.
static inline int up_watch_slow(up_hint_budget *b, up_watch_stats *late, uint64_t frame, long major) {
    if (late) late->slow++;
    if (major <= 0) return 0;
    if (late) {
        late->faults++;
        if (frame >= b->until) late->rearms++;
    }
    up_hint_fault(b, frame);
    return 1;
}

static up_file_hint up_hint_pending;
static int up_hint_active;
// Early hints arriving during an upload used to get dropped. Keep two
// bounded offsets (no guest mapping), never a job descriptor. A pending
// deswizzle takes priority and replay never waits for file advice.
enum { UP_HINT_DEPTH = 2, UP_HINT_LIFE_NS = 50000000 };
typedef struct {
    up_file_hint hint;
    uint64_t frame, at;
} up_hint_slot;
typedef struct { up_hint_slot slot[UP_HINT_DEPTH]; unsigned n; } up_hint_queue;
static up_hint_queue up_hint_deferred;
static _Atomic unsigned up_hint_buffered, up_hint_drained, up_hint_expired;
static inline void up_hint_prune(up_hint_queue *q, uint64_t now) {
    unsigned n = 0;
    for (unsigned i = 0; i < q->n; ++i)
        if (now - q->slot[i].at < UP_HINT_LIFE_NS) q->slot[n++] = q->slot[i];
    if (n < q->n) atomic_fetch_add_explicit(&up_hint_expired, q->n-n, memory_order_relaxed);
    q->n = n;
}
static inline int up_hint_queued(const up_hint_queue *q, up_file_hint h) {
    for (unsigned i = 0; i < q->n; ++i) {
        const up_file_hint *x = &q->slot[i].hint;
        if (x->fd == h.fd && x->offset == h.offset && x->bytes >= h.bytes) return 1;
    }
    return 0;
}
static inline int up_hint_push(up_hint_queue *q, up_file_hint h, uint64_t frame, uint64_t now) {
    if (q->n >= UP_HINT_DEPTH || !h.issue || !h.bytes || h.bytes > 6u * UP_HINT_LIMIT ||
        up_hint_queued(q, h)) return 0;
    q->slot[q->n++] = (up_hint_slot){h,frame,now};
    return 1;
}
static inline up_hint_slot up_hint_pop(up_hint_queue *q) {
    up_hint_slot first = q->slot[0];
    if (--q->n) q->slot[0] = q->slot[1];
    return first;
}

// Cheap admission before looking up a file piece on the initializing thread.
// No retries on contention, and a late thread cannot reopen an older frame.
enum { UP_AHEAD_ATTEMPTS = 4, UP_AHEAD_RECENT = 8 };
static inline int up_ahead_ticket(_Atomic uint64_t *next, uint64_t frame, uint64_t until) {
    if (frame >= until || frame >= UINT64_MAX / UP_AHEAD_ATTEMPTS) return 0;
    uint64_t first = frame * UP_AHEAD_ATTEMPTS;
    uint64_t old = atomic_load_explicit(next, memory_order_relaxed);
    if (old >= first + UP_AHEAD_ATTEMPTS) return 0;
    return atomic_compare_exchange_strong_explicit(next, &old, (old < first ? first : old) + 1,
                                                    memory_order_relaxed, memory_order_relaxed);
}

// Accessed only under up_strip_mu. If an early request already covered the
// same file bytes, replay need not give the kernel the same advice again.
typedef struct { int fd; uint64_t offset, frame; size_t bytes; } up_ahead_entry;
typedef struct { up_ahead_entry recent[UP_AHEAD_RECENT]; unsigned write; } up_ahead_history;
static inline int up_ahead_seen(const up_ahead_history *a, up_file_hint h, uint64_t frame) {
    for (unsigned i = 0; i < UP_AHEAD_RECENT; ++i) {
        const up_ahead_entry *e = &a->recent[i];
        if (e->bytes && e->fd == h.fd && e->offset == h.offset && e->bytes >= h.bytes &&
            frame - e->frame < 8) return 1;
    }
    return 0;
}
static inline void up_ahead_save(up_ahead_history *a, up_file_hint h, uint64_t frame) {
    a->recent[a->write++ % UP_AHEAD_RECENT] = (up_ahead_entry){h.fd, h.offset, frame, h.bytes};
}

// Optional work only. Never start or wait for a thread for read-ahead.
// While the helper is issuing a file hint it owns no stripe, so replay
// can complete a concurrent upload on its own and cancel the offer.
enum { UP_HINT_BUSY, UP_HINT_SENT, UP_HINT_RECENT };
static up_ahead_history up_history;
static _Atomic unsigned up_hint_yields;
// A copy can arrive while the primary stripe helper is in a multi-page
// file request. Stop at a chunk boundary and leave the tail eligible for
// a later request. Called by that helper only, with no mutex held.
static inline int up_hint_yield_copy(int fd, uint64_t offset, size_t issued) {
    pthread_mutex_lock(&up_strip_mu);
    int yield = up_strip_pending != NULL;
    if (yield) {
        for (unsigned i=0; i<UP_AHEAD_RECENT; ++i) {
            up_ahead_entry *e=&up_history.recent[i];
            if (e->fd==fd && e->offset==offset && e->bytes>issued) e->bytes=issued;
        }
        atomic_fetch_add_explicit(&up_hint_yields,1,memory_order_relaxed);
    }
    pthread_mutex_unlock(&up_strip_mu);
    return yield;
}
static inline int up_hint_send(up_file_hint h, uint64_t frame, int early, int buffer) {
    if (pthread_mutex_trylock(&up_strip_mu)) return UP_HINT_BUSY;
    int ok = UP_HINT_BUSY;
    uint64_t now = up_hint_deferred.n || buffer ? up_strip_clock() : 0;
    if (up_hint_deferred.n) up_hint_prune(&up_hint_deferred, now);
    if (up_ahead_seen(&up_history, h, frame) || up_hint_queued(&up_hint_deferred, h)) {
        ok = UP_HINT_RECENT;
    } else if (up_strip_started > 0) {
        if (!up_strip_busy && !up_hint_active && !up_hint_pending.issue && !up_hint_deferred.n) {
            ok = UP_HINT_SENT;
            if (early) up_ahead_save(&up_history, h, frame);
            up_hint_pending = h;
            pthread_cond_signal(&up_strip_work);
        } else if (early && buffer && up_hint_push(&up_hint_deferred, h, frame, now)) {
            ok = UP_HINT_SENT;
            atomic_fetch_add_explicit(&up_hint_buffered, 1, memory_order_relaxed);
            pthread_cond_signal(&up_strip_work);
        }
    }
    pthread_mutex_unlock(&up_strip_mu);
    return ok;
}
static inline int up_hint_submit(up_file_hint h, uint64_t frame, int early) {
    return up_hint_send(h, frame, early, 0);
}
static inline int up_hint_offer(up_file_hint h) {
    return up_hint_submit(h, 0, 0) == UP_HINT_SENT;
}

// One BC block row gives four texel rows. Decode a stripe from the just
// unswizzled scratch rows while hot. Only the last stripe may have a partial
// block, and the existing decoder clips it to the mip's true edge.
static int up_strip_copy(up_stripes *j, uint32_t layer, uint32_t first, uint32_t limit) {
    const uint8_t *src = (const uint8_t *)j->src + layer * j->src_stride;
    uint8_t *dst = (uint8_t *)j->dst + layer * j->dst_stride;
    if (nvn_deswizzle_rows(&j->layout, src, dst, j->pitch, first, limit)) return -1;
    const up_bc *bc = &j->bc;
    if (bc->decode) {
        size_t stride = (size_t)bc->width * bc->px;
        uint32_t y = first * 4, end = limit == j->layout.rows ? bc->height : limit * 4;
        bc->decode(bc->conv, dst + first * j->pitch, j->pitch, bc->width, end - y,
                   bc->dst + y * stride, stride, bc->px);
    }
    return 0;
}

// Split a medium 2D texture's main mip on complete GOB rows. Start
// a heavy tail early so the other thread can still take main-mip rows
// during the tail copy. Only the ticket order changes.
static inline uint32_t up_mip_ticket(uint32_t ticket, uint32_t count, int tail_first) {
    return tail_first ? (ticket ? ticket - 1 : count - 1) : ticket;
}
static int up_single_take(up_stripes *j, uint64_t *copied) {
    const up_array_plan *p = j->array;
    for (;;) {
        uint32_t ticket = atomic_fetch_add_explicit(&j->next, 1, memory_order_relaxed);
        if (ticket >= j->count) return 0;
        // Split the large first tail level from the rest. Claim both
        // before the row stripes so a late helper can still steal work.
        uint32_t rows = j->count - 1u - j->split_tail;
        if (j->split_tail) ticket = ticket < 2 ? rows + ticket : ticket - 2;
        else ticket = up_mip_ticket(ticket, j->count, p->tail_first);
        if (ticket >= rows) {
            unsigned first = ticket == rows ? 1 : 2;
            unsigned end = j->split_tail && first == 1 ? 2 : p->levels;
            for (unsigned l = first; l < end; l++) {
                const nvn_row_layout *r = &p->rows[l];
                uint8_t *dst = (uint8_t *)j->dst + p->offset[l];
                if (nvn_deswizzle_rows(r, j->src, dst, r->row_bytes, 0, r->rows)) return -1;
                if (copied) *copied += p->stride[l];
            }
        } else {
            const nvn_row_layout *r = p->rows;
            uint32_t first = ticket * j->step;
            uint32_t end = r->rows - first > j->step ? first + j->step : r->rows;
            if (nvn_deswizzle_rows(r, j->src, j->dst, r->row_bytes, first, end)) return -1;
            if (copied) *copied += (uint64_t)(end - first) * r->row_bytes;
        }
    }
}

// Interleave the row tickets of two or three neighboring layers. Issuing
// adjacent stripes from the same cold layer can stall all workers on the
// same pages. The layers remain sequential within each window, and a
// delayed helper never owns a fixed range. Exclude any prepared prefix
// before transposing the last (possibly incomplete) window.
static inline uint32_t up_layer_ticket(uint32_t ticket, uint32_t per, uint32_t layers,
                                       uint32_t prepared, uint32_t lanes) {
    if (lanes < 2 || !per) return ticket;
    uint32_t layer = ticket / per;
    uint32_t start = layer - (layer - prepared) % lanes;
    if (lanes > layers - start) lanes = layers - start;
    uint32_t within = ticket - start * per;
    return start * per + (within % lanes) * per + within / lanes;
}

// DMA staging is still mip-major. Align each ticket to full block rows
// when practical so two different owners do not fault the same GOB stack.
static inline uint32_t up_bulk_step(const nvn_row_layout *r, int spread) {
    uint32_t step = 8 * (1 + (128 * 1024 - 1) / 8 / r->row_bytes);
    if (spread && r->th <= 4) {
        uint32_t block = 8u << r->th;
        uint32_t aligned = (step + block - 1) & ~(block - 1);
        if ((uint64_t)aligned * r->row_bytes <= (512u << 10) && aligned < r->rows)
            return aligned;
    }
    return step;
}

static int up_array_take(up_stripes *j, uint64_t *copied) {
    const up_array_plan *p = j->array;
    for (;;) {
        uint32_t ticket = atomic_fetch_add_explicit(&j->next, 1, memory_order_relaxed);
        if (ticket >= j->count) return 0;
        // One ticket covers a stripe of mip 0 or all smaller mips of one layer.
        uint32_t first, end, level = 0, limit = p->levels, block = 0;
        if (j->per_layer) {
            if (j->lanes)
                ticket = up_layer_ticket(ticket, j->per_layer, p->layers, p->prepared_layers, j->lanes);
            first = ticket / j->per_layer;
            end = first + 1;
            block = ticket % j->per_layer;
            if (p->levels > 1 && block + 1 == j->per_layer) level = 1;
            else limit = 1;
        } else {
            first = ticket * j->step;
            end = p->layers - first > j->step ? first + j->step : p->layers;
        }
        for (uint32_t y = first; y < end; y++) {
            if (y < p->prepared_layers) continue;
            const uint8_t *src = (const uint8_t *)j->src + y * j->src_stride;
            const up_layer_group *g = p->group;
            if (g) while (y >= g->first + g->count) ++g;
            size_t base = g && level ? g->count * p->stride[0] : 0;
            for (uint32_t l = level; l < limit; l++) {
                const nvn_row_layout *r = &p->rows[l];
                uint8_t *dst;
                if (g) {
                    dst = g->dst + base + (y - g->first) * p->stride[l];
                    base += g->count * p->stride[l];
                } else dst = (uint8_t *)j->dst + p->offset[l] + y * p->stride[l];
                uint32_t lo = 0, hi = r->rows;
                if (j->per_layer && !l) {
                    lo = block * j->step;
                    if (hi - lo > j->step) hi = lo + j->step;
                }
                if (nvn_deswizzle_rows(r, src, dst, r->row_bytes, lo, hi)) return -1;
                if (copied) *copied += (uint64_t)(hi - lo) * r->row_bytes;
            }
        }
    }
}

// The mutex publishes the descriptor and synchronizes completion. Tickets only
// allocate disjoint ranges. A late helper never owns a reserved half of the mip.
static int up_grid_take(up_stripes *j, uint64_t *copied) {
    const up_array_plan *p=j->array;
    const up_mip_grid *g=j->grid;
    for (;;) {
        uint32_t ticket=atomic_fetch_add_explicit(&j->next,1,memory_order_relaxed);
        if (ticket>=j->count) return 0;
        ticket=up_layer_ticket(ticket,j->per_layer,p->layers,p->prepared_layers,j->lanes);
        uint32_t y=ticket/j->per_layer, k=ticket%j->per_layer;
        const uint8_t *src=(const uint8_t *)j->src + y*p->src_stride;
        unsigned l=0;
        while (l<g->tail && k>=g->end[l]) ++l;
        uint32_t start=l ? g->end[l-1] : 0;
        // Keep the tiny mip tail together. Every destination row is owned
        // by exactly one ticket, including a short final stripe.
        unsigned limit=l==g->tail ? p->levels : l+1;
        for (;l<limit;++l) {
            const nvn_row_layout *r=p->rows+l;
            uint32_t lo=l<g->tail ? (k-start)*g->step[l] : 0, hi=r->rows;
            if (l<g->tail && hi-lo>g->step[l]) hi=lo+g->step[l];
            uint8_t *dst=(uint8_t *)j->dst+p->offset[l]+y*p->stride[l];
            if (nvn_deswizzle_rows(r,src,dst,r->row_bytes,lo,hi)) return -1;
            if (copied) *copied+=(uint64_t)(hi-lo)*r->row_bytes;
        }
    }
}
static int up_strip_take(up_stripes *j, uint64_t *copied) {
    if (j->grid) return up_grid_take(j,copied);
    if (j->array) return j->array->layers == 1 ? up_single_take(j, copied) : up_array_take(j, copied);
    uint32_t rows = j->layout.rows;
    for (;;) {
        uint32_t ticket = atomic_fetch_add_explicit(&j->next, 1, memory_order_relaxed);
        if (ticket >= j->count) return 0;
        uint32_t layer = j->src_stride ? ticket / j->per_layer : 0;
        uint32_t first = (ticket - layer * j->per_layer) * j->step;
        uint32_t limit = rows - first > j->step ? first + j->step : rows;
        if (up_strip_copy(j, layer, first, limit)) return -1;
        if (copied) *copied += (uint64_t)(limit - first) * j->layout.row_bytes;
    }
}

static void *up_strip_thread(void *arg) {
    int burst = arg != NULL;
    up_stripes **pending = burst ? &up_burst_pending : &up_strip_pending;
    pthread_cond_t *work = burst ? &up_burst_work : &up_strip_work;
#ifdef __ANDROID__
    pthread_setname_np(pthread_self(), burst ? "vk-tex-array" : "vk-tex");
#endif
    pthread_mutex_lock(&up_strip_mu);
    for (;;) {
        while (!*pending && (burst || (!up_hint_pending.issue && !up_hint_deferred.n)))
            pthread_cond_wait(work, &up_strip_mu);
        if (!*pending && !up_hint_pending.issue) {
            up_hint_prune(&up_hint_deferred, up_strip_clock());
            if (!up_hint_deferred.n) continue;
            up_hint_slot next = up_hint_pop(&up_hint_deferred);
            up_hint_pending = next.hint;
            up_ahead_save(&up_history, next.hint, next.frame);
            atomic_fetch_add_explicit(&up_hint_drained, 1, memory_order_relaxed);
        }
        if (!*pending) {
            up_file_hint h = up_hint_pending;
            up_hint_pending.issue = NULL;
            up_hint_active = 1;
            pthread_mutex_unlock(&up_strip_mu);
            h.issue(h.fd, h.offset, h.bytes);
            pthread_mutex_lock(&up_strip_mu);
            up_hint_active = 0;
            continue;
        }
        up_stripes *j = *pending;
        *pending = NULL;
        up_strip_running++;
        pthread_mutex_unlock(&up_strip_mu);
        uint64_t copied = 0;
        int result = up_strip_take(j, &copied);
        pthread_mutex_lock(&up_strip_mu);
        j->helper_error |= result;
        j->helper_bytes += copied;
        if (burst) j->burst_bytes += copied;
        if (!--up_strip_running) pthread_cond_signal(&up_strip_done);
    }
    return NULL;
}

static int up_strip_offer(up_stripes *j) {
    pthread_mutex_lock(&up_strip_mu);
    if (!up_strip_started) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, up_strip_thread, NULL)) up_strip_started = -1;
        else { pthread_detach(thread); up_strip_started = 1; }
    }
    int offer = up_strip_started > 0 && !up_strip_busy;
    if (offer) {
        up_strip_busy = 1;
        // A helper inside posix_fadvise cannot claim any rows. Borrow
        // the existing array helper in its place for an admitted burst.
        j->relief = j->relief_ok && up_hint_active && up_burst_started > 0;
        if (!j->relief) {
            up_strip_pending = j;
            pthread_cond_signal(&up_strip_work);
        }
        if (j->array && (j->array->layers > 1 || j->share_chain || j->relief || j->grid)) {
            if (!up_burst_started && (j->array->layers > 1 || j->grid)) {
                pthread_t thread;
                if (pthread_create(&thread, NULL, up_strip_thread, &up_burst_started)) up_burst_started = -1;
                else { pthread_detach(thread); up_burst_started = 1; }
            }
            if (up_burst_started > 0) {
                j->chain_offered = j->share_chain || j->relief;
                up_burst_pending = j;
                pthread_cond_signal(&up_burst_work);
            }
            if (j->lanes)
                j->lanes = 1u + !up_hint_active + (up_burst_started > 0);
        }
    }
    pthread_mutex_unlock(&up_strip_mu);
    return offer;
}

static int up_strip_dispatch(up_stripes *job, uint64_t bytes, up_strip_stats *stats) {
    uint32_t first = 0;
    if (job->array && job->array->prepared_layers) {
        uint32_t n = job->array->prepared_layers;
        first = job->per_layer ? n * job->per_layer : n / job->step;
    }
    atomic_init(&job->next, first);
    if (!up_strip_offer(job)) {
        job->lanes = 0;
        return up_strip_take(job, NULL);
    }
    int error = up_strip_take(job, NULL);
    uint64_t join_start = up_strip_clock();
    pthread_mutex_lock(&up_strip_mu);
    // Cancel both unclaimed offers before waiting for owners. A helper
    // delayed by file advice can never claim this stack descriptor later.
    up_strip_pending = up_burst_pending = NULL;
    while (up_strip_running) pthread_cond_wait(&up_strip_done, &up_strip_mu);
    up_strip_busy = 0;
    pthread_mutex_unlock(&up_strip_mu);
    stats->wait_ns += up_strip_clock() - join_start;
    stats->jobs++;
    stats->bc_jobs += job->bc.decode != NULL;
    stats->bytes += bytes;
    stats->helper_bytes += job->helper_bytes;
    if (!job->chain_offered) stats->burst_bytes += job->burst_bytes;
    return error || job->helper_error ? -1 : 0;
}

// Large single-level 2D arrays can use the same stripe workers as mip
// chains. Require enough whole layers for the dispatch and a tight, aligned
// partition across two existing 16 MiB blocks, even with odd layer counts.
static inline int up_surface_shape(const nvn_texdesc *d, uint32_t layers, size_t total) {
    if (d->target != 4 || d->levels != 1 || d->samples > 1 || layers < 8 || layers > 32 ||
        total <= (16u << 20) || total > (32u << 20) || total % layers) return 0;
    size_t per = total / layers, first = ((16u << 20) / per) * per;
    // An odd-width 16-bit layer need not be four-byte aligned. Only
    // group boundaries are buffer offsets in the packed Vulkan copies.
    return !(total & 3) && !(first & 3) && total - first <= (16u << 20);
}

// Both the ordinary grouped planner and the contiguous suffix planner
// require exactly the same NVN geometry and packed destination strides.
static int up_array_layout(const nvn_texdesc *d, uint32_t layers, size_t storage, size_t total,
                           size_t layer_limit, up_strip_stats *stats, up_array_plan *out) {
    nvn_texlayout t;
    nvn_tex_layout(d, &t);
    if (t.layers != layers || !t.layer_size || t.layer_size > layer_limit ||
        t.layer_size * layers != storage || t.size != storage) return 0;
    up_array_plan p = {.levels=d->levels, .layers=layers};
    size_t offset = 0;
    for (unsigned l = 0; l < p.levels; l++) {
        nvn_row_layout *r = &p.rows[l];
        if (up_strip_prepare(d, l, 0, r, stats) || r->slices != 1 || !r->row_bytes || !r->rows ||
            r->base >= t.layer_size) return 0;
        uint64_t stride = (uint64_t)r->row_bytes * r->rows;
        if (stride > t.layer_size - r->base || stride > (total - offset) / layers) return 0;
        p.offset[l] = offset;
        p.stride[l] = (size_t)stride;
        offset += p.stride[l] * layers;
    }
    if (offset != total) return 0;
    p.src_stride = (size_t)t.layer_size;
    *out = p;
    return 1;
}

// Compact arrays group adjacent layers. Bigger layers get a ticket each.
// A single 2D chain splits rows. Validate every stride and destination before
// publishing work. Unsupported layouts retain the existing per-mip path.
static int up_plan_array(const nvn_texdesc *d, uint32_t layers, size_t storage, size_t total,
                         int enabled, int extend, up_strip_stats *stats, up_array_plan *out) {
    int surface = extend && up_surface_shape(d, layers, total);
    if (!enabled || !nvn_gob_switch2 || !d->width || !d->height || (d->flags & 0x50) ||
        (!surface && d->levels < 2) || d->levels > UP_MIP_LIMIT)
        return 0;
    if (layers == 1) {
        if (!extend || d->target != 1 || total < UP_CHAIN_MIN || total > UP_CHAIN_MAX) return 0;
    } else if (!surface && (d->target != 4 || layers < 64 || layers > 2048 || total < 1024 * 1024))
        return 0;
    return up_array_layout(d,layers,storage,total,
                           surface ? 8u << 20 : extend ? 1024u << 10 : 128u << 10,stats,out);
}

// A validated prefix already lives in one contiguous staging allocation.
// No Vulkan group boundaries are needed for this suffix. Do not loosen
// up_surface_shape or the normal array heuristic for unprepared uploads.
static inline int up_plan_stream_suffix(const nvn_texdesc *d, uint32_t layers,
                                        size_t storage, size_t total, unsigned prepared,
                                        int enabled, up_strip_stats *stats, up_array_plan *out) {
    if (!enabled || !nvn_gob_switch2 || !prepared || prepared>=layers ||
        layers<8 || layers>2048 || d->target!=4 || d->depth!=layers ||
        !d->levels || d->levels>UP_MIP_LIMIT || d->samples<0 || d->samples>1 ||
        !d->width || d->width>8192 || !d->height || d->height>8192 || (d->flags&0x50) ||
        !total || total>storage || total%layers || storage%layers) return 0;
    size_t layer=storage/layers;
    if (!layer || scene_stream_span(storage,layer,layers,8u<<20,8u<<20)/layer<prepared) return 0;
    up_array_plan plan;
    if (!up_array_layout(d,layers,storage,total,8u<<20,stats,&plan) ||
        plan.rows[0].row_bytes<64) return 0;
    plan.prepared_layers=prepared;
    *out=plan;
    return 1;
}

// Validate the entire partition before a worker can access any of it.
static int up_group_array(up_array_plan *p, const up_layer_group *g, unsigned count, size_t total) {
    if (!g || !count || count > UP_GROUP_MAX || p->layers < 2 || !total || total % p->layers) return 0;
    size_t per = total / p->layers;
    uint32_t next = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!g[i].dst || !g[i].count || g[i].first != next || g[i].count > p->layers - next ||
            g[i].bytes != per * g[i].count) return 0;
        next += g[i].count;
    }
    if (next != p->layers || !p->levels || p->levels > UP_MIP_LIMIT) return 0;
    unsigned last = p->levels - 1;
    if (p->offset[last] > total || p->stride[last] * p->layers != total - p->offset[last]) return 0;
    p->group = g;
    return 1;
}

static int up_bulk_enabled(void) {
    static _Thread_local int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("DM_VK_TEX_BULK");
        enabled = !getenv("DM_VK_SAFE") && !(e && *e == '0');
    }
    return enabled;
}

static inline int up_spread_enabled(void) {
    static _Thread_local int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("DM_VK_UPLOAD_SPREAD");
        enabled = up_bulk_enabled() && (!e || *e != '0');
    }
    return enabled;
}

// A complete layer can also fit the unused end of an already mapped block
// in this chunk. Keep a suffix larger than the pool admission threshold:
// shrinking it below that point could force a fresh full block allocation.
// The first slice still has room for a previously prepared prefix.
static inline uint32_t up_tail_layers(uint64_t used, uint64_t capacity, uint64_t align,
                                      size_t remaining, size_t layer, size_t block,
                                      int first, uint64_t *offset) {
    if (!align || !layer || layer > block || remaining <= block || used > capacity ||
        remaining % layer) return 0;
    uint64_t pad = (align - used % align) % align;
    if (pad > capacity - used) return 0;
    uint64_t fit = (capacity - used - pad) / layer;
    size_t limit = (remaining - block - 1) / layer;
    if (fit > limit) fit = limit;
    if (!fit || fit > UINT32_MAX || fit * layer < (first ? 8u << 20 : 2u << 20)) return 0;
    *offset = used + pad;
    return (uint32_t)fit;
}

// Private contiguous buffers have no 16 MiB group boundary. Use the same
// whole-layer work queue for an oversized unprepared surface or a medium
// array even when no mapped group or asynchronous prefix was available.
static inline int up_plan_contiguous(const nvn_texdesc *d, uint32_t layers, size_t storage,
                                     size_t total, up_strip_stats *stats, up_array_plan *out) {
    if (!nvn_gob_switch2 || d->target != 4 || d->depth != layers ||
        layers < 8 || layers > 2048 || !d->levels || d->levels > UP_MIP_LIMIT ||
        d->samples < 0 || d->samples > 1 || (d->flags & 0x50) ||
        !d->width || !d->height || d->width > 8192 || d->height > 8192 ||
        total < (16u << 20) || total > (128u << 20) || total > storage ||
        total % layers || storage % layers) return 0;
    up_array_plan p;
    if (!up_array_layout(d, layers, storage, total, 8u << 20, stats, &p) ||
        p.rows[0].row_bytes < 64) return 0;
    *out = p;
    return 1;
}

// Combine independent levels of a 2D image or a small array. The
// previous path scheduled each large mip with a separate wait and ran
// remaining mips serially. Do not cross an upload, conversion or barrier.
static int up_dispatch_grid(const nvn_texdesc *d, unsigned layers, size_t storage,
                            const void *src, void *dst, size_t total, unsigned prepared,
                            up_strip_stats *stats) {
    if (!nvn_gob_switch2 || !layers || layers>=64 || prepared>=layers ||
        !d->levels || d->levels>UP_MIP_LIMIT || !d->width || !d->height ||
        d->width>8192 || d->height>8192 || d->samples>1 || (d->flags&0x50) ||
        d->target!=(layers==1 ? 1 : 4) || (layers>1 && d->depth!=layers) ||
        total<=(768u<<10) || total>(64u<<20) || total>storage ||
        (d->levels==1 && layers>1) || !src || !dst) return 0;
    up_array_plan p;
    if (!up_array_layout(d,layers,storage,total,64u<<20,stats,&p)) return 0;
    size_t left=total/layers;
    if (left*(layers-prepared)<(768u<<10)) return 0;
    up_mip_grid g={.tail=p.levels};
    uint32_t per=0;
    for (unsigned l=0;l<p.levels;++l) {
        if (left<=(96u<<10)) { g.tail=l; ++per; break; }
        g.step[l]=up_bulk_step(&p.rows[l],1);
        per+=1+(p.rows[l].rows-1)/g.step[l];
        g.end[l]=per;
        left-=p.stride[l];
    }
    if (!per || per>(UINT32_MAX-3u)/layers || per*(layers-prepared)<4) return 0;
    p.prepared_layers=prepared;
    up_stripes job={.src=src,.dst=dst,.src_stride=p.src_stride,.array=&p,.grid=&g,
                    .per_layer=per,.count=layers*per,.lanes=3};
    size_t work=total/layers*(layers-prepared);
    uint64_t before=stats->wait_ns;
    if (up_strip_dispatch(&job,work,stats)) return -1;
    ++stats->grid_jobs;
    stats->grid_bytes+=work;
    stats->grid_tickets+=per*(layers-prepared);
    stats->grid_help+=job.helper_bytes;
    stats->grid_wait_ns+=stats->wait_ns-before;
    return 1;
}

static int up_dispatch_array(const up_array_plan *plan, const void *src, void *dst, size_t total,
                             up_strip_stats *stats, up_chain_budget *share) {
    uint32_t layers = plan->layers;
    if (plan->prepared_layers && (layers < 2 || plan->prepared_layers > layers ||
        (plan->group && plan->prepared_layers > plan->group[0].count &&
         !(plan->levels==1 && plan->prepared_groups)))) return -1;
    if (layers && plan->prepared_layers == layers) return 1;
    up_stripes job = {.src=src, .dst=dst, .src_stride=(size_t)plan->src_stride, .array=plan};
    if (layers == 1) {
        if (plan->rows[0].row_bytes < 64 || plan->stride[0] >= UP_SERIAL_BYTES) return 0;
        job.step = 8 * (1 + (48 * 1024 - 1) / 8 / plan->rows[0].row_bytes);
        job.count = 2 + (plan->rows[0].rows - 1) / job.step;
        if (job.count < 4) return 0;
        job.relief_ok = share != NULL;
        job.share_chain = share && job.count >= 6 && total >= (256u << 10);
        if (job.share_chain && plan->tail_first && plan->levels >= 3 &&
            plan->stride[1] >= (48u << 10)) {
            job.step = 8 * (1 + (32 * 1024 - 1) / 8 / plan->rows[0].row_bytes);
            job.count = 3 + (plan->rows[0].rows - 1) / job.step;
            job.split_tail = 1;
            ++stats->chain_split;
        }
        uint64_t before = stats->wait_ns;
        if (up_strip_dispatch(&job, total, stats)) return -1;
        if (job.chain_offered) {
            ++stats->chain_offers;
            stats->chain_second += job.burst_bytes;
            if (job.relief) ++stats->chain_relief;
            else stats->chain_backoff += up_chain_feedback(share, job.burst_bytes, stats->wait_ns - before);
        }
        stats->tail_first += plan->tail_first;
        stats->burst_join_ns += stats->wait_ns - before;
        stats->single_jobs++;
        stats->single_bytes += total;
        stats->single_helper_bytes += job.helper_bytes;
        return 1;
    }
    int wide = plan->src_stride > (128u << 10);
    job.step = wide ? 1 : (uint32_t)((128u << 10) / plan->src_stride);
    job.count = 1 + (layers - 1) / job.step;
    if (job.count < 8) return 0;
    const nvn_row_layout *main = plan->rows;
    if (total >= (16u << 20) && plan->stride[0] >= (384u << 10) &&
        main->row_bytes >= 64 && main->rows >= 24 && up_bulk_enabled()) {
        // Target 128 KiB rounded up to complete GOB rows. Reserve one
        // ticket for each nonempty tail and one terminal fetch per worker.
        int spread = layers - plan->prepared_layers >= 2 && up_spread_enabled();
        job.step = up_bulk_step(main, spread);
        job.lanes = spread ? 3u : 0u;   // narrowed under the worker mutex
        job.per_layer = 1 + (main->rows - 1) / job.step + (plan->levels > 1);
        if (job.per_layer > (UINT32_MAX - 3u) / layers) return 0;
        job.count = layers * job.per_layer;
    }
    uint64_t before = stats->wait_ns;
    size_t work = total - total / layers * plan->prepared_layers;
    if (up_strip_dispatch(&job, work, stats)) return -1;
    if (job.per_layer) {
        ++stats->bulk_arrays;
        if (job.lanes > 1) {
            ++stats->spread_arrays;
            stats->spread_bytes += work;
        }
        stats->bulk_tickets += job.count - job.per_layer * plan->prepared_layers;
        stats->bulk_join_ns += stats->wait_ns - before;
    }
    stats->wide_jobs += wide;
    stats->array_jobs++;
    stats->array_bytes += work;
    return 1;
}

static int up_strip_array_mode(const nvn_texdesc *d, uint32_t layers, const void *src, size_t storage,
                               void *dst, size_t total, int enabled, int extend, int burst, up_strip_stats *stats,
                               up_chain_budget *share) {
    if (burst && enabled && extend && layers == 1 && d->target == 1 && nvn_gob_switch2 &&
        total >= UP_CHAIN_MIN && total <= UP_CHAIN_MAX) {
        // Obtain the entry only after staging and any nested replay.
        // up_dispatch_array waits for every owner before returning.
        // No texture data, storage pointers or job counters are cached.
        up_row_cache *c = up_rows_for(d);
        up_array_plan *p = &c->plan;
        if (p->layers == 1) {
            unsigned last = p->levels - 1;
            if (storage != p->src_stride || total != p->offset[last] + p->stride[last]) return 0;
            ++stats->burst_plans;
        } else {
            if (!up_plan_array(d, layers, storage, total, enabled, extend, stats, p)) return 0;
            p->tail_first = total - p->stride[0] >= 48u * 1024;
        }
        return up_dispatch_array(p, src, dst, total, stats, share);
    }
    up_array_plan plan;
    if (!up_plan_array(d, layers, storage, total, enabled, extend, stats, &plan)) return 0;
    return up_dispatch_array(&plan, src, dst, total, stats, NULL);
}

static int up_strip_array(const nvn_texdesc *d, uint32_t layers, const void *src, size_t storage,
                          void *dst, size_t total, int enabled, int extend, up_strip_stats *stats,
                          up_chain_budget *share) {
    static _Thread_local int burst = -1;
    if (burst < 0) {
        const char *e = getenv("DM_VK_TEX_BURST");
        burst = !(e && *e == '0');
    }
    return up_strip_array_mode(d, layers, src, storage, dst, total, enabled, extend, burst, stats, share);
}

static int up_strip_run(up_stripes *job, uint32_t layers, up_strip_stats *stats) {
    uint32_t rows = job->layout.rows, width = job->layout.row_bytes;
    // Aim for 128 KiB, rounding up to a whole GOB row. Tail columns and the
    // final partial GOB row use exactly the same copy code as serial decoding.
    // BC decompression costs more per input byte. Keep four tickets even
    // for a 512x512 BC4 texture (128 KiB compressed).
    uint32_t budget = job->bc.decode ? 32 * 1024 : 128 * 1024;
    job->step = 8 * (1 + (budget - 1) / 8 / width);
    job->per_layer = 1 + (rows - 1) / job->step;
    // Leave enough space for both participants' final, out-of-range ticket.
    if (job->per_layer > (UINT32_MAX - 2u) / layers) return -1;
    job->count = job->per_layer * layers;
    return up_strip_dispatch(job, (uint64_t)width * rows * layers, stats);
}


static int up_strip_decode(const nvn_texdesc *d, unsigned l, unsigned layer, const void *src,
                           void *dst, size_t pitch, size_t size, int enabled, up_strip_stats *stats) {
    if (!enabled || !nvn_gob_switch2 || d->target == 2)
        return nvn_deswizzle(d, l, layer, src, dst, pitch);

    up_stripes j = {.src = src, .dst = dst, .pitch = pitch};
    if (up_strip_prepare(d, l, layer, &j.layout, stats) || pitch < j.layout.row_bytes) return -1;
    uint32_t rows = j.layout.rows, width = j.layout.row_bytes;
    if (size < UP_SERIAL_BYTES || width < 64 || rows < 16 || (uint64_t)width * rows < UP_SERIAL_BYTES)
        return nvn_deswizzle_rows(&j.layout, src, dst, pitch, 0, rows);
    return up_strip_run(&j, 1, stats);
}

// Only for software BC uploads. The caller owns one mip-sized scratch
// buffer. Return 0 to retain its original two-pass path, 1 on completion.
static int up_strip_bc(const nvn_texdesc *d, unsigned l, unsigned layer, const void *src,
                       void *scratch, size_t pitch, up_bc bc, int enabled, up_strip_stats *stats) {
    if (!enabled || !nvn_gob_switch2 || !bc.decode || d->target == 2 ||
        d->format < 0x41 || d->format > 0x50 || !bc.width || bc.height < 64 ||
        l >= 32 || (d->height >> l) != bc.height || (d->width >> l ? d->width >> l : 1) != bc.width ||
        pitch * (uint64_t)((bc.height - 1) / 4 + 1) < 128 * 1024)
        return 0;
    up_stripes j = {.src = src, .dst = scratch, .pitch = pitch, .bc = bc};
    if (up_strip_prepare(d, l, layer, &j.layout, stats) || j.layout.slices != 1 ||
        j.layout.row_bytes != pitch || j.layout.rows != (bc.height - 1) / 4 + 1) return 0;
    return up_strip_run(&j, 1, stats) ? -1 : 1;
}

// The input advances by an entire tiled mip chain per layer, the output
// by one tightly packed level. A single offer covers all faces at this mip.
// Return 0 to use the per-layer path, 1 for a completed batch, -1 on error.
static int up_strip_layers(const nvn_texdesc *d, unsigned l, uint32_t layers, const void *src,
                           void *dst, size_t pitch, size_t size, int enabled, up_strip_stats *stats) {
    if (!enabled || !nvn_gob_switch2 || layers < 2 || !size || size > SIZE_MAX / layers ||
        (d->target != 4 && d->target != 8 && d->target != 9))
        return 0;
    nvn_texlayout t;
    nvn_tex_layout(d, &t);
    if (layers != t.layers || !t.layer_size || t.layer_size > SIZE_MAX / layers) return 0;
    up_stripes j = {.src = src, .dst = dst, .pitch = pitch,
                    .src_stride = (size_t)t.layer_size, .dst_stride = size};
    if (nvn_prepare_rows(d, l, 0, &j.layout) || j.layout.slices != 1 || !pitch ||
        j.layout.row_bytes != pitch ||
        size / pitch != j.layout.rows || size % pitch) return 0;
    // Reuse one layout across tiny mip tails too, without waking a helper.
    if (size * layers < 512 * 1024 || j.layout.rows < 8 || pitch < 64) {
        for (uint32_t y = 0; y < layers; y++)
            if (up_strip_copy(&j, y, 0, j.layout.rows)) return -1;
        stats->layout_hits += layers - 1;
        return 1;
    }
    return up_strip_run(&j, layers, stats) ? -1 : 1;
}
