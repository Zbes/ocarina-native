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

// A raw pointer marks only a few mandatory chunks at first. Look for a
// separate, adjacent run before that pool is drained at the next tick.
// Samples authorize storage preparation only, never a live placement.
// Never split a larger run just to fit an available scratch allocation.
typedef struct { unsigned begin, end; size_t bytes; } pool_lab_run;
enum { POOL_LAB_MIN = 32u << 20, POOL_LAB_MAX = 256u << 20, POOL_LAB_CHUNKS = 512 };

static inline size_t pool_lab_limit(uint64_t available_mib, int pressure, int high_end,
                                    uint64_t piece, uint64_t placed, uint64_t cap) {
    if (pressure || !high_end || available_mib < 2304 || (cap && placed >= cap)) return 0;
    uint64_t n = piece < POOL_LAB_MAX ? piece : POOL_LAB_MAX;
    // Leave room for normal placement even if a prediction is late.
    if (cap && n > (cap - placed) / 2) n = (cap - placed) / 2;
    return n >= POOL_LAB_MIN ? (size_t)n : 0;
}
static inline pool_lab_run pool_lab_largest(const uint8_t *state, unsigned chunks, size_t bytes,
                                              size_t chunk, size_t limit) {
    pool_lab_run best = {0};
    if (!state || !chunks || chunks > POOL_LAB_CHUNKS || !bytes || !chunk ||
        (bytes - 1) / chunk != chunks - 1 || limit < POOL_LAB_MIN) return best;
    unsigned i = 0;
    while (i < chunks) {
        if (state[i]) { ++i; continue; }
        unsigned start = i;
        while (i < chunks && !state[i]) ++i;
        size_t end = i == chunks ? bytes : i * chunk;
        size_t n = end - start * chunk;
        if (n >= POOL_LAB_MIN && n <= limit && n > best.bytes)
            best = (pool_lab_run){start, i, n};
    }
    return best;
}
