#include "../pool_budget.h"
#include <assert.h>
#include <stdio.h>

typedef struct { unsigned first, end, probes; } pages;
static int touched(void *arg, unsigned k) {
    pages *p = arg;
    assert(k < 256);
    ++p->probes;
    return k >= p->first && k < p->end;
}
static void test_ahead(void) {
    uint8_t state[256] = {2,2}; // immediate pointer range already placed
    unsigned first = 0, end = 0;
    pages p = {2,115,0};
    assert(pool_ahead_run(state,115,0,16,touched,&p,&first,&end));
    assert(first == 2 && end == 115 && p.probes <= 19);
    // Every dense run that reaches an edge or the middle is detectable.
    for (unsigned lo=2; lo<=240; ++lo) for (unsigned hi=lo+16; hi<=256; ++hi) {
        p = (pages){lo,hi,0};
        int found = pool_ahead_run(state,256,0,16,touched,&p,&first,&end);
        assert(p.probes <= 19);
        assert(found == (lo==2 || hi==256 || (lo<=129 && hi>129)));
        if (found) assert(first==lo && end==hi);
    }
    state[49] = 1; // pending write splits the range, leave it unchanged
    p = (pages){0,200,0};
    assert(pool_ahead_run(state,200,0,16,touched,&p,&first,&end));
    assert(first==50 && end==200 && state[49]==1);
    p = (pages){0,0,0};
    assert(!pool_ahead_run(state,200,0,16,touched,&p,&first,&end) && p.probes==3);
    assert(!pool_ahead_run(state,257,0,16,touched,&p,&first,&end));
    assert(!pool_ahead_run(state,15,0,16,touched,&p,&first,&end));
    uint64_t m=1u<<20, n=226*m;
    assert(pool_ahead_room(n,256*m,2500,0,0,0,0));
    assert(!pool_ahead_room(n,256*m,2499,0,0,0,0));
    assert(!pool_ahead_room(n,256*m,4096,1,0,0,0));
    assert(!pool_ahead_room(n,n-1,4096,0,0,0,0));
    assert(!pool_ahead_room(n,256*m,4096,0,10*m,462*m-1,0));
    assert(pool_ahead_room(n,256*m,4096,0,10*m,462*m,n));
    assert(!pool_ahead_room(n,256*m,4096,0,10*m,512*m,32*m));
    assert(!pool_ahead_room(31*m,256*m,4096,0,0,0,0));
    assert(!pool_ahead_room(257*m,512*m,4096,0,0,0,0));
}

static void test_tick_budget(void) {
    // 1.9.11: past 6 ms in one tick the remaining pools defer, but
    // never past the 16 ms slack, and a fresh tick runs at once.
    uint64_t since = 0, t = UINT64_C(9000000000);
    assert(!pool_budget_defer_place(5999999, &since, t) && !since);
    assert(pool_budget_defer_place(6000000, &since, t) && since == t);
    assert(pool_budget_defer_place(90000000, &since, t + 15999999));
    assert(!pool_budget_defer_place(90000000, &since, t + 16000000) && !since);
    assert(!pool_budget_defer_place(0, &since, t + 20000000));
    // 1.9.12: one pool's run places in slices. The first slice of a
    // call always runs (progress), later slices only inside the
    // 6 ms budget, and a remainder deferred 64 ms gets one double
    // slice, so a 100-chunk run spreads over ticks but still lands.
    assert(pool_place_slice(90000000, 0, 0) == GM_POOL_PLACE_SLICE);
    assert(pool_place_slice(5999999, 1, 0) == GM_POOL_PLACE_SLICE);
    assert(pool_place_slice(6000000, 1, 0) == 0);
    assert(pool_place_slice(90000000, 0, GM_POOL_PLACE_SLACK_NS - 1) == GM_POOL_PLACE_SLICE);
    assert(pool_place_slice(90000000, 0, GM_POOL_PLACE_SLACK_NS) == GM_POOL_PLACE_SLICE_LATE);
    assert(pool_place_slice(90000000, 1, GM_POOL_PLACE_SLACK_NS) == 0);
    unsigned chunks = 0;
    for (unsigned tick = 0; chunks < 100; ++tick) {
        uint64_t age = tick * 33000000ull;
        unsigned slice = pool_place_slice(90000000, 0, age);
        assert(slice);
        chunks += slice;
        assert(tick < 13);   // landed inside about 200 ms at a tick a frame
    }
}
int main(void) {
    test_tick_budget();
    test_ahead();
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
    {
        pool_budget_cycle p={.next=now+3000000};
        size_t m=1u<<20;
        assert(!pool_budget_revisit(&p,5,5,16*m,now));
        assert(!pool_budget_revisit(&p,2,5,4*m,now));
        assert(pool_budget_revisit(&p,2,5,16*m,now));
        assert(p.left==1 && p.next==now+200000 && pool_budget_next(&p,5)==2);
        p.resume=1;
        assert(!pool_budget_revisit(&p,4,5,16*m,now));
        assert(pool_pair_allowed(305*m,256*m,0,49*m,2304,0,1));
        assert(pool_pair_allowed(320*m,256*m,0,64*m,2304,0,1));
        assert(!pool_pair_allowed(321*m,256*m,0,65*m,2304,0,1));
        assert(!pool_pair_allowed(305*m,256*m,0,48*m,2304,0,1));
        assert(!pool_pair_allowed(305*m,256*m,m,49*m,2304,0,1));
        assert(!pool_pair_allowed(305*m,256*m,0,49*m,2303,0,1));
        assert(!pool_pair_allowed(305*m,256*m,0,49*m,2304,1,1));
        assert(!pool_pair_allowed(305*m,256*m,0,49*m,2304,0,0));
        assert(!pool_pair_allowed(256*m,256*m,0,0,2304,0,1));
        assert(pool_cold_split(226*m,226*m,1,1,0,2048,1));
        assert(!pool_cold_split(226*m,225*m,1,1,0,2048,1));
        assert(!pool_cold_split(226*m,226*m,1,0,0,2048,1));
        assert(!pool_cold_split(226*m,226*m,0,1,0,2048,1));
        assert(!pool_cold_split(226*m,226*m,1,1,1,2048,1));
        assert(!pool_cold_split(226*m,226*m,1,1,0,2047,1));
        assert(!pool_cold_split(226*m,226*m,1,1,0,2048,0));
    }
    assert(GM_POOL_BUDGET_PROBES == 64);
    // A contiguous 116 x 2 MiB placement spans two bounded lookahead slices.
    pool_budget_cycle p = {0};
    unsigned first = 116;
    pool_budget_restart(&p, 1, t);
    assert(pool_budget_next(&p,1)==0);
    pool_probe_pause(&p,0,19,400,500,3,64,0);
    assert(pool_budget_next(&p,1)==0 && !p.left);
    assert(pool_probe_resume(&p,0,19,400,500,3,&first)==64 && !first);
    assert(!pool_probe_resume(&p,0,19,400,500,3,&first));
    for (int i=0;i<5;i++) {
        first=116;
        pool_probe_pause(&p,0,19,400,500,3,64,0);
        assert(!pool_probe_resume(&p,i==0,19+(i==1),400+(i==2),500+(i==3),3+(i==4),&first));
        assert(first==116);
    }
    pool_probe_pause(&p,0,19,400,500,3,64,0);
    pool_budget_restart(&p,1,t);
    assert(!pool_probe_resume(&p,0,19,400,500,3,&first));
    pool_reserve slot={0};
    uint64_t cap=pool_reserve_cap(2304,0,1), bytes=116u<<21;
    assert(!pool_reserve_cap(2047,0,1) && !pool_reserve_cap(4096,0,0));
    assert(!pool_reserve_store(&slot,&b,bytes,pool_reserve_cap(2200,0,1),t));
    assert(!pool_reserve_store(&slot,&b,cap+1,cap,t));
    assert(pool_reserve_store(&slot,&b,bytes,cap,t));
    assert(!pool_reserve_store(&slot,&p,bytes,cap,t));
    assert(!pool_reserve_take(&slot,bytes-1));
    assert(pool_reserve_take(&slot,bytes)==&b && slot.reused_bytes==bytes);
    assert(!pool_reserve_take(&slot,bytes));
    assert(pool_reserve_store(&slot,&p,bytes,cap,t));
    assert(pool_reserve_trim(&slot,pool_reserve_cap(4100,1,1),now)==&p);
    assert(pool_reserve_store(&slot,&b,bytes,cap,t));
    assert(!pool_reserve_trim(&slot,cap,t+UINT64_C(11999999999)));
    assert(pool_reserve_trim(&slot,cap,t+UINT64_C(12000000000))==&b);
    assert(slot.stores==3 && slot.takes==1 && slot.trims==2);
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
