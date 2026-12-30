#include "../pool_budget.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    pool_budget_cycle b = {0};
    uint64_t t = UINT64_C(5000000000), now = t + 24000000;
    pool_budget_restart(&b, 4041, t);
    assert(!pool_budget_due(&b, now-1, t, 8192, 0, 0));
    assert(!pool_budget_due(&b, now, t, 2047, 0, 0));
    assert(!pool_budget_due(&b, now, t, 8192, 1, 0));
    assert(!pool_budget_due(&b, now, t, 8192, 0, 1));
    assert(pool_budget_due(&b, now, t, 2048, 0, 0));
    assert(!pool_budget_due(&b, t + 180000000, t, 8192, 0, 0));
    assert(!pool_budget_due(&b, t + GM_POOL_BUDGET_PERIOD_NS, t, 8192, 0, 0));
    unsigned next = 0, steps = 0;
    while (b.left) {
        unsigned n = 0;
        for (; n < GM_POOL_BUDGET_VISITS && b.left; ++n) assert(pool_budget_next(&b, 4041) == next++);
        assert(n && n <= 96);
        ++steps;
    }
    assert(next == 4041 && steps == 43);
    assert(pool_budget_next(&b, 4041) == 4041);
    pool_budget_restart(&b, 5, now);
    assert(pool_budget_next(&b, 0) == 0 && b.left == 5);
    assert(pool_budget_next(&b, 4) == 0 && pool_budget_next(&b, 1) == 0);
    assert(!pool_budget_candidate(GM_POOL_BUDGET_MIN-1, GM_POOL_BUDGET_MAX));
    assert(pool_budget_candidate(GM_POOL_BUDGET_MIN, GM_POOL_BUDGET_MIN));
    assert(pool_budget_candidate(GM_POOL_BUDGET_MAX, GM_POOL_BUDGET_MAX));
    assert(!pool_budget_candidate(GM_POOL_BUDGET_MAX, GM_POOL_BUDGET_MAX-1));
    assert(!pool_budget_candidate(GM_POOL_BUDGET_MAX+1, UINT64_MAX));
    assert(GM_POOL_BUDGET_PROBES == 64);
    uint64_t since = 0;
    assert(pool_budget_defer_merge(1, 0, &since, t) && since == t);
    assert(pool_budget_defer_merge(1, 0, &since, t+GM_POOL_BUDGET_MERGE_SLACK_NS-1) && since == t);
    assert(!pool_budget_defer_merge(1, 0, &since, t+GM_POOL_BUDGET_MERGE_SLACK_NS) && since == 0);
    assert(pool_budget_defer_merge(1, 0, &since, t));
    assert(!pool_budget_defer_merge(1, 1, &since, t+1) && !since);
    assert(pool_budget_defer_merge(1, 0, &since, t));
    assert(!pool_budget_defer_merge(0, 0, &since, t+1) && !since);
    assert(pool_budget_defer_merge(1, 0, &since, t));
    assert(!pool_budget_defer_merge(1, 0, &since, t-1) && !since);
    puts("PASS: bounded pool lookahead, memory gates, cursor invalidation, mandatory placement and merge deadline");
    return 0;
}
