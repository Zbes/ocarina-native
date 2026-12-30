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
} pool_budget_cycle;

static inline void pool_budget_restart(pool_budget_cycle *s, unsigned count, uint64_t now) {
    s->left = count;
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
