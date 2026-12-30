#pragma once
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>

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

// Publication and cancellation compete for ownership of the one buffer.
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
