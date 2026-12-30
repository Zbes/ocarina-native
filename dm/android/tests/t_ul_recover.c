#include <assert.h>
#include <stdio.h>
#include "../../gfx/nvn/ul_recover.h"

static ul_epoch display(int hz) {
    return (ul_epoch){.period=1000000000ull / hz, .cap=60,
                      .minimum=nvn_fstep_cap_refreshes(hz,60)};
}
static void mode(int hz, int expected) {
    ul_epoch e = display(hz), last = {0};
    assert(ul_epoch_changed(&last,e));
    assert(!ul_epoch_changed(&last,e));
    ul_epoch fit = e; fit.period -= 1000;
    assert(!ul_epoch_changed(&last,fit));
    assert(ul_recovery_hold(fit) == expected);
    int k = ul_recovery_hold(e);
    assert(k == expected && k > e.minimum);
    uint64_t now = 46613000000ull, end = 46444000000ull;
    assert(ul_resume_trial(e,k,k,k+1,now,end));
    assert(!ul_resume_trial(e,k,k,k,now,end));
    assert(!ul_resume_trial(e,k,k+1,k+2,now,end));
    assert(!ul_resume_trial(e,k,0,k+1,now,end));
    assert(!ul_resume_trial(e,k,k,3*k,now,end));
    assert(!ul_resume_trial(e,k,k,k+1,end,now));
    assert(!ul_resume_trial(e,k,k,k+1,end+1000000000ull,end));
    assert(ul_room(k,k+1,k+0.15,1,0.75,0.9,k+1));
    assert(!ul_room(k,k+1,k+0.15,k,0.75,0.9,k+1));
    assert(!ul_room(k,k+1,k+0.15,1,k,0.9,k+1));
    assert(!ul_room(k,k+1,k*1.2,1,0.75,0.9,k+1));
    assert(!ul_room(k,k+1,k+0.15,1,0.75,0.9,k+3));
    assert(!ul_room(k,k,k,1,0.75,1,k));
    ul_probe q;
    ul_probe_start(&q,k+1,k,now);
    int rc = UL_WAIT;
    uint64_t at = now;
    while (rc == UL_WAIT && at-now < 800000000ull) {
        at += (uint64_t)k * e.period;
        rc = ul_probe_tick(&q,at,k,1,k-0.1);
    }
    assert(rc == UL_KEPT && at-now >= 600000000ull && at-now < 640000000ull);
    assert(!ul_may_probe(k,0,0,at,q.after));
    assert(ul_may_probe(k,0,0,now+15000000000ull,q.after));
    assert(!ul_may_probe(k,1,0,now+15000000000ull,q.after));
    assert(!ul_may_probe(k,0,0.71,now+15000000000ull,q.after));

    ul_probe_start(&q,k+1,k,now);
    for (int i=1; i<=3; ++i)
        assert(ul_probe_tick(&q,now+i*70000000ull,k+3,1,k+2) == (i<3 ? UL_WAIT : UL_BACK));
    ul_probe_start(&q,k+1,k,now);
    assert(ul_probe_tick(&q,now-1,k,1,k) == UL_BACK);
    assert(ul_probe_tick(&q,now+1000000000ull,k,1,k) == UL_BACK);
    for (int i=1; i<=12; ++i)
        assert(ul_probe_tick(&q,now+i*50000000ull,k,0,k) == (i<12 ? UL_WAIT : UL_BACK));
    ul_probe_start(&q,k+1,k,now);
    for (int i=1; i<=12; ++i)
        assert(ul_probe_tick(&q,now+i*50000000ull,k+1,1,k+0.5) == (i<12 ? UL_WAIT : UL_BACK));

    e.request = 30; e.fixed = k;
    assert(ul_epoch_changed(&last,e) && !ul_recovery_hold(e));
    e.request = 31;
    assert(ul_epoch_changed(&last,e) && !ul_recovery_hold(e));
    e.request = e.fixed = 0; e.movie = 1;
    assert(ul_epoch_changed(&last,e) && !ul_recovery_hold(e));
    e.movie = 0; e.tdp = 1;
    assert(ul_epoch_changed(&last,e) && !ul_recovery_hold(e));
    e.tdp = 0; e.cap = 30;
    assert(ul_epoch_changed(&last,e) && !ul_recovery_hold(e));
    e.cap = 60;
    assert(ul_epoch_changed(&last,e) && ul_recovery_hold(e) == k);
    assert(ul_epoch_changed(&last,display(hz == 120 ? 60 : 120)));
}
int main(void) {
    uint64_t last = 0;
    assert(ul_late_sample(1.25,3.51,7.62,71,&last) == 7.62);
    assert(ul_late_sample(1.25,3.51,7.62,71,&last) == 3.51);
    assert(ul_late_sample(5.5,3.51,7.62,70,&last) == 5.5);
    assert(ul_late_sample(1,2,7.25,72,&last) == 7.25);
    assert(ul_late_sample(1,5,0,0,&last) == 5 && last == 72);
    assert(ul_resume_trial(display(120),4,4,8,46613000000ull,46444000000ull));
    assert(ul_window_ready(30,27) && !ul_window_ready(30,26));
    assert(!ul_window_ready(7,7) && ul_window_ready(8,8));
    assert(!ul_recovery_hold(display(48)) && !ul_recovery_hold(display(250)));
    assert(!ul_recovery_hold((ul_epoch){.cap=60}));
    mode(60,2); mode(90,3); mode(120,4); mode(144,5); mode(165,6); mode(240,8);
    puts("PASS: measured recovery cadence, expiry, load rollback, mode and cap transitions");
    return 0;
}
