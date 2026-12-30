#include <assert.h>
#include <stdio.h>
#include "../display_pace.h"
int main(void) {
    const unsigned rates[] = {60,90,120,144,165};
    for (unsigned i=0;i<sizeof rates/sizeof rates[0];++i) {
        uint64_t r=(1000000000ull+rates[i]/2)/rates[i];
        dp_choice same=dp_pick(r,r+r/200), fallback=dp_pick(r,0);
        assert(same.grid && same.period==r+r/200);
        assert(fallback.period==r && !fallback.grid);
        assert(dp_pick(0,r).grid==(rates[i]<=120));
        assert(!dp_retry_ns(r,r+r/200,0));
        assert(dp_retry_ns(r,0,2) && !dp_retry_ns(r,0,3));
        for (unsigned j=0;j<sizeof rates/sizeof rates[0];++j) {
            uint64_t old=1000000000ull/rates[j];
            if (i==j) continue;
            dp_choice conflict=dp_pick(r,old);
            assert(!conflict.grid && conflict.period==r && !dp_same(r,old));
            assert(dp_retry_ns(r,old,0) && !dp_retry_ns(r,old,3));
        }
        uint64_t n=1000000000ull, period=3*r;
        for (int f=0;f<6000;++f) {
            uint64_t now=n+(uint64_t)(f%47)*r/100;
            assert(dp_keep_start(n,now,period,r)==n);
            assert(dp_keep_start(n,now,r,r)==now);
            assert(dp_keep_start(n,n+r/2,period,r)==n+r/2);
            assert(dp_keep_start(n,n+5*period,period,r)==n+5*period);
            n+=period;
        }
    }
    assert(!dp_pick(4166667,4166667).grid);
    assert(!dp_pick(8333333,4166667).grid && dp_pick(8333333,4166667).period==8333333);
    assert(!dp_pick(0,0).period && !dp_pick(1,UINT64_MAX).period);
    assert(dp_pick(0,16666667).grid);
    assert(!dp_pick(0,6060606).grid);
    assert(dp_same(16666667,16683350) && !dp_same(8333333,11111111));
    assert(dp_keep_start(0,40000,33333333,8333333)==40000);
    puts("PASS: 60/90/120/144/165 Hz, stale modes, 240 Hz timeline, bounded deadline recovery");
    return 0;
}
