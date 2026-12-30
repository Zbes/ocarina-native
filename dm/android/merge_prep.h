#pragma once
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>
#include <pthread.h>

// gm_seg_giveback restores sparse anonymous backing after the GPU is
// idle and the pool frozen. Test a word first for dense data, then use
// libc's vector comparison instead of branching on each of 512 words.
// Always inspect exactly one 4 KiB guest page, even on a 16 KiB host.
static inline int gm_page_has_data(const void *page) {
    static const unsigned char zeros[4096];
    uint64_t first;
    memcpy(&first, page, sizeof first);
    return first || memcmp((const unsigned char *)page + sizeof first,
                           zeros, sizeof zeros - sizeof first) != 0;
}

// Only queue behind a live owner of the single preparation slot. While
// pending, a cross-piece binding still takes its normal copy path. Never
// delay required placement, the owner's merge or the timeout fallback.
static inline int gm_queue_merge(int state, int live_owner, uint64_t elapsed, uint64_t limit) {
    return live_owner && (state == 1 || state == 2) && elapsed < limit;
}

enum { GM_PREP_MIN = 8u << 20, GM_TAIL_LIMIT = 64u << 20 };
static inline int gm_retry_merge(uint64_t failed, uint64_t now) {
    return !failed || now < failed || now - failed >= UINT64_C(2000000000);
}
enum { GM_EMPTY, GM_BUILDING, GM_READY, GM_FAILED, GM_CANCEL };
typedef struct {
    uintptr_t owner, lo;
    size_t total, offset, n;
} gm_prep_key;

// A prepared piece must match gm_swap's partition exactly. The owner
// and total distinguish a chunk placement or another pool at the same VA.
static inline int gm_same_pool(gm_prep_key k, uintptr_t owner, uintptr_t lo, size_t total) {
    return owner && k.owner == owner && k.lo == lo && k.total == total;
}
static inline int gm_same_piece(gm_prep_key k, gm_prep_key wanted) {
    return gm_same_pool(k, wanted.owner, wanted.lo, wanted.total) &&
           k.offset == wanted.offset && k.n && k.n == wanted.n;
}
// The prepared AHB can replace the original mappings in one transaction.
// A partial placement could strand an old piece crossing the new boundary.
static inline int gm_direct_ok(gm_prep_key k, uintptr_t owner, uintptr_t lo,
                               size_t n, uint64_t piece, int frozen, int all_ahb) {
    return frozen && all_ahb && n && n <= piece && !k.offset && k.n == n &&
           gm_same_pool(k, owner, lo, n);
}
// A failed import leaves the old mappings intact. If MAP_FIXED itself
// fails, gm_place1_ahb restores a complete anonymous copy instead.
enum { GM_KEEP_OLD, GM_USE_NEW, GM_USE_ANON };
static inline int gm_direct_result(int placed, int map_failed) {
    return placed ? GM_USE_NEW : map_failed ? GM_USE_ANON : GM_KEEP_OLD;
}

// A busy lock at a submission boundary need not abandon the entire
// remaining warm-up. A single retry budget covers the whole allocation.
enum { GM_WARM_RETRIES = 8, GM_WARM_STEP = 2u << 20 };
static inline int gm_warm_retry(int state, unsigned retries) {
    return state == GM_BUILDING && retries < GM_WARM_RETRIES;
}
static inline int gm_fits(uint64_t bytes, uint64_t need, uint64_t cap) {
    return !cap || (bytes <= cap && need <= cap - bytes);
}
static inline size_t gm_prep_bytes(size_t total, size_t offset, uint64_t piece,
                                   uint64_t placed, uint64_t cap, int pressure) {
    if (!piece || piece > (256u << 20) || pressure || offset >= total || offset % piece) return 0;
    size_t left = total - offset;
    size_t n = left < piece ? left : (size_t)piece;
    if (n < GM_PREP_MIN || !gm_fits(placed, n, cap)) return 0;
    if (!offset) return n;
    // Only overlap a small final piece. The caller has accepted the
    // preceding piece but has not charged it yet. Reserve enough for
    // a direct fallback too, in case the worker misses the deadline.
    if (left > GM_TAIL_LIMIT || left > piece || !gm_fits(placed, piece + 2*n, cap)) return 0;
    return n;
}

// Prepare exactly two pieces before freezing the pool. Keep the normal
// tail's conservative allowance for cancellation plus a direct fallback.
static inline size_t gm_pair_tail(gm_prep_key first, uint64_t piece, uint64_t placed,
                                  uint64_t cap, int pressure, int enabled) {
    if (!enabled || !first.owner || first.offset || !first.n || first.n != piece ||
        first.total <= first.n || first.lo > UINTPTR_MAX - first.total ||
        gm_prep_bytes(first.total, 0, piece, placed, cap, pressure) != first.n) return 0;
    return gm_prep_bytes(first.total, first.n, piece, placed, cap, pressure);
}

// A failed or cancelled second allocation never invalidates the first.
// Consume the second only after publication of the pair for this owner.
static inline int gm_pair_ready(gm_prep_key first, gm_prep_key tail,
                                size_t allowed, int state, int mapped) {
    return state == GM_READY && mapped && allowed && !first.offset && first.n &&
           first.total > first.n && allowed == first.total - first.n &&
           tail.offset == first.n && tail.n == allowed &&
           gm_same_pool(tail, first.owner, first.lo, first.total);
}

// Publication and cancellation compete for ownership of the entire slot.
// Only the worker frees a cancelled build. A published result belongs to
// the placement thread, including any partial resources on failure.
static inline int gm_cancel_build(_Atomic int *state) {
    int expected = GM_BUILDING;
    return atomic_compare_exchange_strong(state, &expected, GM_CANCEL);
}
static inline int gm_publish_build(_Atomic int *state, int ok) {
    int expected = GM_BUILDING;
    return atomic_compare_exchange_strong(state, &expected, ok ? GM_READY : GM_FAILED);
}

// After preparation the idle allocator can copy part of a large, frozen
// pool into the very same buffer. The replay starts copying immediately.
// Both threads pull disjoint stripes. Leave a tail to the replay so the
// helper can retire early, including when the two cores differ in speed.
enum { GM_STRIPE_BYTES = 512u << 10, GM_STRIPE_TAIL = 2u << 20, GM_STRIPE_MIN = 16u << 20 };
enum { GM_STRIPE_IDLE, GM_STRIPE_OFFER, GM_STRIPE_ACTIVE, GM_STRIPE_DONE };
typedef struct {
    unsigned char *dst;
    const unsigned char *src;
    size_t bytes, helped;
    _Atomic size_t next;
    int state;   // preparation mutex, including the lifetime of src and dst
} gm_stripes;

static inline int gm_stripes_ok(gm_prep_key k, int prepared, int frozen, int pressure) {
    return prepared && frozen && !pressure && k.owner && !k.offset &&
           k.n == k.total && k.n >= GM_STRIPE_MIN && k.n <= (256u << 20);
}
static inline int gm_stripes_offer(gm_stripes *g, pthread_mutex_t *mu, pthread_cond_t *cv,
                                   void *dst, const void *src, size_t bytes) {
    if (bytes < GM_STRIPE_MIN || bytes > (256u << 20) || pthread_mutex_trylock(mu)) return 0;
    int ok = g->state == GM_STRIPE_IDLE;
    if (ok) {
        g->dst = dst;
        g->src = src;
        g->bytes = bytes;
        g->helped = 0;
        atomic_store_explicit(&g->next, 0, memory_order_relaxed);
        g->state = GM_STRIPE_OFFER;
        pthread_cond_signal(cv);
    }
    pthread_mutex_unlock(mu);
    return ok;
}
static inline size_t gm_stripes_run(gm_stripes *g, int helper) {
    size_t end = g->bytes - (helper ? GM_STRIPE_TAIL : 0), copied = 0;
    size_t off = atomic_load_explicit(&g->next, memory_order_relaxed);
    while (off < end) {
        size_t n = end - off < GM_STRIPE_BYTES ? end - off : GM_STRIPE_BYTES;
        if (!atomic_compare_exchange_weak_explicit(&g->next, &off, off+n,
                                                    memory_order_relaxed, memory_order_relaxed)) continue;
        memcpy(g->dst+off, g->src+off, n);
        copied += n;
        off += n;
    }
    return copied;
}
// Enter and leave with the preparation mutex held. No allocation,
// pool lock, driver call or signal-handler work in this path.
static inline void gm_stripes_help_locked(gm_stripes *g, pthread_mutex_t *mu, pthread_cond_t *cv) {
    if (g->state != GM_STRIPE_OFFER) return;
    g->state = GM_STRIPE_ACTIVE;
    pthread_mutex_unlock(mu);
    size_t n = gm_stripes_run(g,1);
    pthread_mutex_lock(mu);
    g->helped = n;
    g->state = GM_STRIPE_DONE;
    pthread_cond_signal(cv);
}
// Revoke an unclaimed job outright. A claimed job must return all
// borrowed addresses before the replay imports or replaces the mapping.
static inline size_t gm_stripes_finish(gm_stripes *g, pthread_mutex_t *mu, pthread_cond_t *cv) {
    pthread_mutex_lock(mu);
    while (g->state == GM_STRIPE_ACTIVE) pthread_cond_wait(cv,mu);
    size_t n = g->helped;
    g->dst = NULL;
    g->src = NULL;
    g->state = GM_STRIPE_IDLE;
    pthread_mutex_unlock(mu);
    return n;
}
