#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>

// The general path spends a second existing 128 KiB ticket during
// fault clusters, never extending outside the live file piece.
enum { UP_LEAD_PAIR = 45, UP_LEAD_DURATION = 60 };

typedef struct {
    uint64_t last;
    int valid;
} up_lead_state;

// Replay alone collects the samples. An earlier warning uses the baseline
// already taken by vt_upload_, never an extra sample on fast uploads.
static inline int up_lead_early(int enabled, int sampled, uint64_t elapsed) {
    return enabled && sampled && elapsed >= 4000000 && elapsed < 8000000;
}
static inline uint64_t up_lead_fault(up_lead_state *s, uint64_t frame, long faults) {
    if (faults < 1) return 0;
    int paired = s->valid && frame >= s->last && frame - s->last <= UP_LEAD_PAIR;
    s->last = frame;
    s->valid = 1;
    if (!paired && faults == 1) return 0;
    return frame > UINT64_MAX - UP_LEAD_DURATION ? UINT64_MAX : frame + UP_LEAD_DURATION;
}

// A wave of small mip chains may arrive after both general advice
// windows have closed. Keep only this narrow class eligible for longer,
// on a cluster or a slow, faulting small copy. Replay arms the window.
enum { UP_SMALL_DURATION = 720, UP_SMALL_MAX = 2u * UP_HINT_LIMIT };
static inline uint64_t up_small_window(uint64_t frame, int cluster, int small,
                                       uint64_t elapsed, long major) {
    if (major < 1 || (!cluster && (!small || elapsed < 8000000))) return 0;
    return frame > UINT64_MAX - UP_SMALL_DURATION ? UINT64_MAX : frame + UP_SMALL_DURATION;
}
static inline int up_small_range(uint64_t size) {
    return size >= UP_HINT_MIN && size <= UP_SMALL_MAX;
}
// Init and replay share one extra attempt per present, including failed
// lookups. Never spin, or let a delayed worker reopen an older frame.
static inline int up_small_ticket(_Atomic uint64_t *next, uint64_t frame,
                                  uint64_t until, int pressure) {
    if (pressure || frame >= until) return 0;
    uint64_t old = atomic_load_explicit(next, memory_order_relaxed);
    return old <= frame && atomic_compare_exchange_strong_explicit(
        next, &old, frame + 1, memory_order_relaxed, memory_order_relaxed);
}

// A long mip chain just above one read-ahead window can stall before a
// fault burst arms the shared ticket. Reserve one attempt on initialization
// alone. Never let replay consume it, and charge even a missed file lookup.
static inline int up_prime_ticket(_Atomic uint64_t *next, uint64_t frame,
                                  uint64_t bytes, unsigned levels, int pressure) {
    return bytes >= UP_HINT_LIMIT && bytes <= UP_SMALL_MAX &&
           levels >= 8 && levels <= UP_MIP_LIMIT &&
           up_small_ticket(next, frame, UINT64_MAX, pressure);
}

// A medium mip chain can cross several file pages before the first fault
// reaches replay. Give 2D chains and short 2D arrays one shared opportunity
// per present, independent of the small-chain and bulk-array budgets.
enum { UP_MEDIUM_MAX = 1536u << 10, UP_MEDIUM_UNITS = 4 };

// A single-level surface and its short arrays can be initialized together
// well before replay. They fall between the medium mip and bulk array
// policies. Admit only a prefix, using the existing four-window limit.
static inline int up_surface_range(uint64_t size, uint64_t stride, unsigned target,
                                    unsigned layers, unsigned levels, unsigned samples) {
    if (size <= UP_MEDIUM_MAX || size > (8u << 20) || samples > 1) return 0;
    if (target == 1) return levels == 1 && layers <= 1;
    return target == 4 && layers >= 2 && layers <= 16 && stride && stride <= size &&
           stride * layers == size &&
           (levels == 1 || (levels >= 8 && levels <= UP_MIP_LIMIT));
}

// One idle helper plus its two deferred slots can take a burst of three.
// Refill one attempt every 15 presents. Charge even a missed lookup or a
// busy helper. Older frames cannot reset debt and contention never spins.
enum { UP_SURFACE_REFILL = 15, UP_SURFACE_BURST = 3 };
static inline int up_surface_ticket(_Atomic uint64_t *next, uint64_t frame, int pressure) {
    const unsigned debt = UP_SURFACE_REFILL * UP_SURFACE_BURST;
    if (pressure || frame > UINT64_MAX - debt) return 0;
    uint64_t old = atomic_load_explicit(next, memory_order_relaxed);
    uint64_t start = old > frame ? old : frame;
    return start <= frame + debt - UP_SURFACE_REFILL &&
           atomic_compare_exchange_strong_explicit(next, &old, start + UP_SURFACE_REFILL,
                                                   memory_order_relaxed, memory_order_relaxed);
}

// During the existing fault window cover the last pages of long chains
// just over 512 KiB, plus single-level surfaces too small for prime.
// Only full pages validated against one file piece are ever requested.
enum { UP_PAGE_SINGLE = 1, UP_PAGE_TAIL = 2, UP_PAGE_CAP = 6u * UP_HINT_LIMIT };
enum { UP_PAGES_LEGACY = 1, UP_PAGES_FINE = 2, UP_FINE_MIN = 4096 };
// In the new policy the extra page ticket looks for long *small* chains
// at init instead of extending 512 KiB requests. Only after a fault and
// never under memory pressure, for virtual pools, arrays or MSAA.
static inline int up_fine_chain(int policy, uint64_t bytes, unsigned target,
                                unsigned levels, unsigned samples) {
    return policy == UP_PAGES_FINE && bytes >= UP_FINE_MIN && bytes < UP_HINT_LIMIT &&
           target == 1 && levels >= 8 && levels <= UP_MIP_LIMIT && samples <= 1;
}
// up_hint_span rejects chains smaller than 32 KiB. Keep that lower bound
// for every other caller. In this class, accept only whole pages inside
// both the live file piece and the texture itself, even for 16 KiB pages.
static inline int up_fine_span(uintptr_t lo, uintptr_t hi, uint64_t off,
                               uintptr_t addr, uint64_t size, size_t page,
                               uint64_t *offset, size_t *bytes) {
    if (size < UP_FINE_MIN || size >= UP_HINT_MIN || !addr || addr < lo || addr >= hi ||
        size > hi - addr || page < UP_FINE_MIN || page > UP_HINT_MIN || (page & (page - 1)) ||
        off > INT64_MAX || addr - lo > INT64_MAX - off) return 0;
    uint64_t start = off + (addr - lo);
    size_t skip = (size_t)(0 - start) & (page - 1);
    if (skip >= size || size > INT64_MAX - start) return 0;
    size_t n = ((size_t)size - skip) & ~(page - 1);
    if (!n) return 0;
    *offset = start + skip;
    *bytes = n;
    return 1;
}
static inline int up_page_kind(uint64_t bytes, unsigned target, unsigned levels,
                               unsigned samples, uint64_t frame, uint64_t until,
                               int pressure, int medium) {
    if (frame >= until || pressure || target != 1 || samples > 1) return 0;
    if (levels == 1 && bytes >= UP_HINT_MIN && bytes < UP_HINT_LIMIT) return UP_PAGE_SINGLE;
    if (medium && levels >= 8 && levels <= UP_MIP_LIMIT &&
        bytes > UP_MEDIUM_UNITS * UP_HINT_LIMIT && bytes <= UP_PAGE_CAP) return UP_PAGE_TAIL;
    return 0;
}
static inline int up_medium_ticket(_Atomic uint64_t *next, uint64_t frame,
                                   uint64_t size, uint64_t stride, unsigned target,
                                   unsigned layers, unsigned levels, unsigned samples,
                                   int pressure) {
    if (size <= UP_SMALL_MAX || size > UP_MEDIUM_MAX ||
        levels < 8 || levels > UP_MIP_LIMIT || samples > 1) return 0;
    if (target == 4) {
        if (layers < 2 || layers > 16 || !stride ||
            stride > size || stride * layers != size) return 0;
    } else if (target != 1) return 0;
    return up_small_ticket(next, frame, UINT64_MAX, pressure);
}

// Init records a queued hint by the object's unique serial. Only a
// successful upload of that same object counts as use, not a cache hit.
// At most one medium hint per present, so each outgoing slot has had
// a full 32 presents to reach replay. Never wait on the other thread.
enum { UP_FEEDBACK_SLOTS = 32, UP_FEEDBACK_HOLD = 60 };
typedef struct {
    _Atomic int busy;
    struct { uint64_t serial, frame; int used; } slot[UP_FEEDBACK_SLOTS];
    uint64_t last, until;
    unsigned next, retired, hits, phase;
} up_medium_feedback;
static inline int up_feedback_enter(up_medium_feedback *f) {
    int empty = 0;
    return atomic_compare_exchange_strong_explicit(&f->busy, &empty, 1,
                                                   memory_order_acquire, memory_order_relaxed);
}
static inline void up_feedback_leave(up_medium_feedback *f) {
    atomic_store_explicit(&f->busy, 0, memory_order_release);
}
static inline int up_medium_skip(up_medium_feedback *f, uint64_t frame,
                                  int burst, int array) {
    if (burst || array || !up_feedback_enter(f)) return 0;
    int skip = frame >= f->last && frame < f->until && (++f->phase & 1u);
    up_feedback_leave(f);
    return skip;
}
// Return 1 for an unmatched, retired hint. Out-of-order arrivals and
// contention simply drop a sample. Reset the rate after a quiet period.
static inline int up_medium_queued(up_medium_feedback *f, uint64_t frame, uint64_t serial) {
    if (!serial || !up_feedback_enter(f)) return 0;
    unsigned i = f->next;
    int expired = 0;
    if (frame <= f->last && f->slot[0].serial) goto done;
    if (frame - f->last > 4 * UP_FEEDBACK_HOLD) {
        for (unsigned j = 0; j < UP_FEEDBACK_SLOTS; j++) f->slot[j].serial = 0;
        i = f->retired = f->hits = 0;
        f->until = 0;
    }
    if (f->slot[i].serial) {
        expired = !f->slot[i].used;
        f->hits += f->slot[i].used;
        if (++f->retired == UP_FEEDBACK_SLOTS) {
            f->until = f->hits < UP_FEEDBACK_SLOTS / 4 && frame <= UINT64_MAX - UP_FEEDBACK_HOLD
                       ? frame + UP_FEEDBACK_HOLD : 0;
            f->retired = f->hits = f->phase = 0;
        }
    }
    f->slot[i].serial = serial;
    f->slot[i].frame = f->last = frame;
    f->slot[i].used = 0;
    f->next = (i + 1) % UP_FEEDBACK_SLOTS;
done:
    up_feedback_leave(f);
    return expired;
}
static inline int up_medium_used(up_medium_feedback *f, uint64_t frame, uint64_t serial) {
    if (!serial || !up_feedback_enter(f)) return 0;
    int used = 0;
    for (unsigned i = 0; i < UP_FEEDBACK_SLOTS; i++) {
        if (f->slot[i].serial != serial || f->slot[i].used ||
            frame < f->slot[i].frame || frame - f->slot[i].frame >= UP_FEEDBACK_SLOTS) continue;
        f->slot[i].used = used = 1;
        break;
    }
    up_feedback_leave(f);
    return used;
}

// Initial coverage for large block-linear 2D arrays, before any fault
// sample. Match the layer and stride bounds of the wide array copier.
// Never speculatively read an entire texture, or grant a fault window.
static inline int up_cold_array(uint64_t size, uint64_t layer, uint32_t layers) {
    return size > (8u << 20) && size <= (256u << 20) &&
           layers >= 64 && layers <= 2048 && layer && layer <= (1u << 20) &&
           size == layer * layers;
}

// The big arrays that arrive in pairs can miss every normal ticket
// during a burst of smaller uploads. Allow two attempts per present in
// each path (init, replay). Bounded even on a failed file lookup. No
// contention loop or reopening a frame from a late initializer.
enum { UP_RELOAD_MIN = 32u << 20, UP_RELOAD_ATTEMPTS = 2 };
static inline int up_reload_ticket(_Atomic uint64_t *next, uint64_t frame) {
    if (frame >= UINT64_MAX / UP_RELOAD_ATTEMPTS) return 0;
    uint64_t first = frame * UP_RELOAD_ATTEMPTS;
    uint64_t old = atomic_load_explicit(next, memory_order_relaxed);
    if (old >= first + UP_RELOAD_ATTEMPTS) return 0;
    uint64_t ticket = (old < first ? first : old) + 1;
    return atomic_compare_exchange_strong_explicit(next, &old, ticket,
                                                   memory_order_relaxed, memory_order_relaxed);
}

// A fault cluster widens to 512 KiB. A costly array fault can briefly
// widen following arrays to 1 MiB. Under pressure return to the ordinary
// ticket path. No hint ever covers more than one validated file piece.
static inline unsigned up_reload_width(uint64_t size, int enabled, int pressure,
                                       int burst, uint64_t frame, uint64_t costly_until) {
    if (!enabled || size < UP_RELOAD_MIN || pressure) return 0;
    return frame < costly_until ? 8u : burst ? 4u : 2u;
}

// Called only after up_hint_span has validated the full texture and
// aligned the first request. Never extend over a partial final page.
static inline size_t up_lead_pages(uint64_t size, uint64_t start, uint64_t aligned,
                                   size_t page, size_t first, unsigned units) {
    if (units != 2 && units != 4 && units != 8) return first;
    if (first != UP_HINT_LIMIT || size <= first || size > (256u << 20) ||
        !page || (page & (page - 1)) || page > UP_HINT_MIN ||
        aligned < start || aligned - start >= page || (aligned & (page - 1))) return first;
    size_t available = (size_t)(size - (aligned - start)) & ~(page - 1);
    size_t n = available > units * UP_HINT_LIMIT ? units * UP_HINT_LIMIT : available;
    if (n <= first || aligned > (uint64_t)INT64_MAX - n) return first;
    return n;
}

static inline size_t up_lead_range(uint64_t size, uint64_t start, uint64_t aligned,
                                   size_t page, size_t first) {
    return up_lead_pages(size, start, aligned, page, first, 2);
}

// Limit the general fault-burst path to smaller textures as before.
static inline size_t up_lead_bytes(uint64_t size, uint64_t layer, uint64_t start,
                                   uint64_t aligned, size_t page, size_t first) {
    if (size > (8u << 20) || (size > (2u << 20) && (!layer || layer > (1u << 20)))) return first;
    return up_lead_range(size, start, aligned, page, first);
}

// A reader can sleep on in-flight I/O without charging a major fault.
// Treat this only as a temporary read-ahead signal. Never infer that a
// page is resident, and exclude CPU work and slow joins from the trigger.
static inline int up_stream_stall(uint64_t size, unsigned levels, uint64_t wall,
                                  int64_t cpu_us, long voluntary, uint64_t join) {
    return size >= UP_HINT_LIMIT && size <= UP_PAGE_CAP &&
           levels >= 6 && levels <= UP_MIP_LIMIT &&
           wall >= 16000000 && join < 1000000 && voluntary > 0 &&
           cpu_us >= 0 && (uint64_t)cpu_us <= wall / 4000;
}
static inline int up_stream_accept(uint64_t frame, uint64_t until, int pressure,
                                   size_t bytes, unsigned levels) {
    return !pressure && frame < until && levels >= 6 && levels <= UP_MIP_LIMIT &&
           bytes >= UP_HINT_MIN && bytes <= UP_PAGE_CAP;
}
