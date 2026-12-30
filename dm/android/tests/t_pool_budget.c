#include "../pool_budget.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    pb_cycle b = {0};
    uint64_t t = UINT64_C(5000000000), now = t + 24000000;
    pb_restart(&b, 4041, t);
    assert(!pb_due(&b, now-1, t, 8192, 0, 0));
    assert(!pb_due(&b, now, t, 2047, 0, 0));
    assert(!pb_due(&b, now, t, 8192, 1, 0));
    assert(!pb_due(&b, now, t, 8192, 0, 1));
    assert(pb_due(&b, now, t, 2048, 0, 0));
    assert(!pb_due(&b, t + 180000000, t, 8192, 0, 0));
    assert(!pb_due(&b, t + PB_PERIOD_NS, t, 8192, 0, 0));
    unsigned next = 0, steps = 0;
    while (b.left) {
        unsigned n = 0;
        for (; n < PB_VISITS && b.left; ++n) assert(pb_next(&b, 4041) == next++);
        assert(n && n <= 96);
        ++steps;
    }
    assert(next == 4041 && steps == 43);
    assert(pb_next(&b, 4041) == 4041);
    pb_restart(&b, 5, now);
    assert(pb_next(&b, 0) == 0 && b.left == 5);
    assert(pb_next(&b, 4) == 0 && pb_next(&b, 1) == 0);
    assert(!pb_candidate(PB_MIN-1, PB_MAX));
    assert(pb_candidate(PB_MIN, PB_MIN));
    assert(pb_candidate(PB_MAX, PB_MAX));
    assert(!pb_candidate(PB_MAX, PB_MAX-1));
    assert(!pb_candidate(PB_MAX+1, UINT64_MAX));
    assert(PB_PROBES == 64);
    uint64_t since = 0;
    assert(pb_defer_merge(1, 0, &since, t) && since == t);
    assert(pb_defer_merge(1, 0, &since, t+PB_MERGE_SLACK_NS-1) && since == t);
    assert(!pb_defer_merge(1, 0, &since, t+PB_MERGE_SLACK_NS) && since == 0);
    assert(pb_defer_merge(1, 0, &since, t));
    assert(!pb_defer_merge(1, 1, &since, t+1) && !since);
    assert(pb_defer_merge(1, 0, &since, t));
    assert(!pb_defer_merge(0, 0, &since, t+1) && !since);
    assert(pb_defer_merge(1, 0, &since, t));
    assert(!pb_defer_merge(1, 0, &since, t-1) && !since);
    puts("PASS: bounded pool lookahead, memory gates, cursor invalidation, mandatory placement and merge deadline");
    return 0;
}
