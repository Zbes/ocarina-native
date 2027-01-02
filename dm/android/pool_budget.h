#pragma once
#include <stddef.h>
#include <stdint.h>

// Keep the existing 200 ms visibility deadline. A tick may look for a
// candidate ahead of it, never break a contiguous placement into pieces.
#define GM_POOL_BUDGET_PERIOD_NS UINT64_C(200000000)
#define GM_POOL_BUDGET_MERGE_SLACK_NS UINT64_C(16000000)
enum { GM_POOL_BUDGET_VISITS = 96, GM_POOL_BUDGET_PROBES = 64, GM_POOL_BUDGET_MIN = 8u << 20, GM_POOL_BUDGET_MAX = 128u << 20 };

typedef struct {
    unsigned cursor, left;
    uint64_t next;
    unsigned run_index, resume, first;
    uintptr_t owner, lo, hi;
    uint64_t generation;
} pool_budget_cycle;

static inline void pool_budget_restart(pool_budget_cycle *s, unsigned count, uint64_t now) {
    s->left = count;
    s->resume = 0;
    s->next = now + UINT64_C(24000000);
}
static inline int pool_budget_due(const pool_budget_cycle *s, uint64_t now, uint64_t last, uint64_t available_mib,
                         int pressure, int busy) {
    return s->left && now >= s->next && now >= last && now-last < UINT64_C(180000000) &&
           available_mib >= 2048 && !pressure && !busy;
}
// An index is a hint only. Pool removals or insertions never leave a
// pointer to a dead entry and can never suppress a normal scan.
static inline unsigned pool_budget_next(pool_budget_cycle *s, unsigned count) {
    if (!s->left || !count) return count;
    if (s->cursor >= count) s->cursor = 0;
    --s->left;
    return s->cursor++;
}
static inline int pool_budget_candidate(uint64_t bytes, uint64_t max_piece) {
    return bytes >= GM_POOL_BUDGET_MIN && bytes <= GM_POOL_BUDGET_MAX && bytes <= max_piece;
}
// The ordinary lookahead often passes a pool before its first raw
// reference. Offer that index one more bounded visit. This index is a
// hint, never a saved pointer or a reason to skip a mandatory scan.
static inline int pool_budget_revisit(pool_budget_cycle *s, unsigned index, unsigned count,
                                       uint64_t bytes, uint64_t now) {
    if (index>=count || bytes<GM_POOL_BUDGET_MIN || s->resume) return 0;
    s->cursor=index;
    if (!s->left) s->left=1;
    if (s->next>now && s->next-now>UINT64_C(200000)) s->next=now+UINT64_C(200000);
    return 1;
}
// A second buffer shares the first one's publication. gm_prep_bytes
// already checked alignment, piece size, and head + two tails of cap
// headroom. The worker must see a complete final piece, never a prefix.
static inline int pool_pair_allowed(size_t total, size_t head, size_t offset, size_t tail,
                                    uint64_t avail, int pressure, int high_end) {
    return high_end && !pressure && avail>=2304 && !offset && head>=GM_POOL_BUDGET_MIN &&
           head<=((size_t)256<<20) && total>head && tail==total-head && tail<=head &&
           tail>=GM_POOL_BUDGET_MIN && tail<=((size_t)64<<20);
}
// A newly discovered run can also share the idle allocator. One
// complete frozen mapping only. No helper reads an unfrozen owner.
static inline int pool_cold_split(size_t total,size_t n,int frozen,int idle,
                                 int pressure,uint64_t avail,int eligible) {
    return frozen && idle && eligible && !pressure && avail>=2048 &&
           n==total && n>=(32u<<20) && n<=(256u<<20);
}

// The first pointer into a large pool often claims just two chunks.
// Predict the dense part of the remaining hole without walking its
// pagemap page by page on the replay thread. Matching is still exact at
// consumption. A gap between samples can only waste the prediction.
enum { GM_AHEAD_MIN = 32u << 20, GM_AHEAD_CHUNKS = 256 };
typedef int (*pool_ahead_probe)(void *, unsigned);
static inline int pool_ahead_run(const uint8_t *state, unsigned count, uint8_t empty,
                                 unsigned min_chunks, pool_ahead_probe touched, void *ctx,
                                 unsigned *first, unsigned *end) {
    if (!min_chunks || count < min_chunks || count > GM_AHEAD_CHUNKS) return 0;
    unsigned a = 0, z = 0;
    for (unsigned k = 0; k < count;) {
        if (state[k] != empty) { ++k; continue; }
        unsigned start = k;
        while (k < count && state[k] == empty) ++k;
        if (k-start > z-a) { a = start; z = k; }
    }
    if (z-a < min_chunks) return 0;
    // Find a written seed, then the two edges. At most 19 pagemap
    // probes even for a half-GiB pool. Never change a chunk's state.
    unsigned seed = a + (z-a)/2;
    if (!touched(ctx,seed)) {
        if (touched(ctx,a)) seed = a;
        else if (touched(ctx,z-1)) seed = z-1;
        else return 0;
    }
    unsigned lo = a, hi = seed;
    while (lo < hi) {
        unsigned mid = lo + (hi-lo)/2;
        if (touched(ctx,mid)) hi = mid;
        else lo = mid+1;
    }
    a = lo;
    lo = seed+1; hi = z;
    while (lo < hi) {
        unsigned mid = lo + (hi-lo)/2;
        if (touched(ctx,mid)) lo = mid+1;
        else hi = mid;
    }
    if (lo-a < min_chunks) return 0;
    *first = a; *end = lo;
    return 1;
}
// Account for both a late worker and the immediate demand fallback.
// The released exact-size reserve, if any, transfers to the worker.
static inline int pool_ahead_room(uint64_t n, uint64_t piece, uint64_t avail_mib, int pressure,
                                  uint64_t placed, uint64_t cap, uint64_t reserved) {
    if (pressure || n < GM_AHEAD_MIN || n > (256u<<20) || n > piece || avail_mib < 2304) return 0;
    uint64_t extra = reserved == n ? 0 : reserved;
    if (extra > (256u<<20) || extra+n > (256u<<20)) return 0;
    uint64_t need = 2*n+extra;
    return (avail_mib-2048) >= ((need+1048575)>>20) &&
           (!cap || (placed <= cap && need <= cap-placed));
}
// Carry just the scan position between bounded probes. Never retain L,
// a pointer to its state, or the result of a placement decision.
static inline void pool_probe_pause(pool_budget_cycle *s, unsigned i, uintptr_t owner,
        uintptr_t lo, uintptr_t hi, uint64_t gen, unsigned k, unsigned first) {
    s->run_index=i; s->owner=owner; s->lo=lo; s->hi=hi; s->generation=gen;
    s->resume=k; s->first=first;
    s->cursor=i; ++s->left;
}
static inline unsigned pool_probe_resume(pool_budget_cycle *s, unsigned i, uintptr_t owner,
        uintptr_t lo, uintptr_t hi, uint64_t gen, unsigned *first) {
    unsigned k=s->resume;
    s->resume=0;
    if (!k || i!=s->run_index || owner!=s->owner || lo!=s->lo ||
        hi!=s->hi || gen!=s->generation) return 0;
    *first=s->first;
    return k;
}
// Keep at most one released BLOB for an exact-size placement. There are
// no Vulkan objects, descriptors, guest mappings or layout decisions in it.
typedef struct {
    void *buffer;
    uint64_t bytes, since, reused_bytes;
    unsigned stores, takes, trims, resumed;
} pool_reserve;
static inline uint64_t pool_reserve_cap(uint64_t avail, int pressure, int eligible) {
    if (!eligible || pressure || avail<2048) return 0;
    return (uint64_t)(avail>=2304 ? 256 : 64)<<20;
}
static inline int pool_reserve_store(pool_reserve *s, void *buf, uint64_t bytes,
                                     uint64_t cap, uint64_t now) {
    if (!buf || s->buffer || bytes<(8u<<20) || bytes>cap) return 0;
    s->buffer=buf; s->bytes=bytes; s->since=now; ++s->stores;
    return 1;
}
static inline void *pool_reserve_trim(pool_reserve *s,uint64_t cap,uint64_t now) {
    if (!s->buffer || (s->bytes<=cap && now>=s->since &&
                       now-s->since<UINT64_C(12000000000))) return NULL;
    void *buf=s->buffer; s->buffer=NULL; s->bytes=0; ++s->trims;
    return buf;
}
static inline void *pool_reserve_take(pool_reserve *s,uint64_t bytes) {
    if (!s->buffer || s->bytes!=bytes) return NULL;
    void *buf=s->buffer; s->buffer=NULL; s->bytes=0;
    ++s->takes; s->reused_bytes+=bytes;
    return buf;
}
// Only cross-piece optimization has an existing copy fallback. A pool
// with a pending raw binding or pointer is never delayed by this budget.
static inline int pool_budget_defer_merge(int busy, int wanted, uint64_t *since, uint64_t now) {
    if (!busy || wanted || (*since && (now < *since || now-*since >= GM_POOL_BUDGET_MERGE_SLACK_NS))) {
        *since = 0;
        return 0;
    }
    if (!*since) *since = now;
    return 1;
}
// One tick's scan/place work is budgeted (1.9.11): in the 1.9.10
// Y700 log a transition tick ran 93 ms (scan 7 ms, the rest placing
// pools one after another on the replay thread), which is the
// visible hitch. Past the budget the remaining pools wait for the
// next tick, but never past the same 16 ms slack a deferred merge
// gets, so the 200 ms visibility deadline above is untouched. The
// first pool of a tick always runs, however long it takes: a single
// placement is not split. DM_VK_POOL_TICK_BUDGET=0 turns it off.
#define GM_POOL_TICK_BUDGET_NS UINT64_C(6000000)
static inline int pool_budget_defer_place(uint64_t elapsed_ns, uint64_t *since, uint64_t now) {
    if (elapsed_ns < GM_POOL_TICK_BUDGET_NS ||
        (*since && (now < *since || now-*since >= GM_POOL_BUDGET_MERGE_SLACK_NS))) {
        *since = 0;
        return 0;
    }
    if (!*since) *since = now;
    return 1;
}
// A single pool's placement is split too (1.9.12): the 1.9.11 tick
// budget deferred whole pools past 6 ms, but the first pool always
// ran and one wanted run of 100+ chunks placed in 76-99 ms, so the
// transition peak was unchanged. A wanted run now places in slices
// of GM_POOL_PLACE_SLICE chunks while the call is inside the tick
// budget; the rest stays wanted for the next tick (or submission).
// The first slice of a call always runs, so progress is guaranteed,
// and a remainder deferred for GM_POOL_PLACE_SLACK_NS gets one
// double slice, so a large run still lands inside about 200 ms even
// at one tick a frame. A run a prepared buffer matches exactly is
// not split by the caller: its warm placement is already paid for.
// DM_VK_POOL_TICK_BUDGET=0 turns the split off with the tick budget.
enum { GM_POOL_PLACE_SLICE = 8, GM_POOL_PLACE_SLICE_LATE = 16 };
#define GM_POOL_PLACE_SLACK_NS UINT64_C(64000000)
static inline unsigned pool_place_slice(uint64_t elapsed_ns, unsigned slices,
                                        uint64_t defer_age_ns) {
    if (!slices)
        return defer_age_ns >= GM_POOL_PLACE_SLACK_NS
                   ? GM_POOL_PLACE_SLICE_LATE : GM_POOL_PLACE_SLICE;
    return elapsed_ns < GM_POOL_TICK_BUDGET_NS ? GM_POOL_PLACE_SLICE : 0;
}
