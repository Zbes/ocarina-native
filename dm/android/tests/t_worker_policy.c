#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../../host/worker_policy.h"

static uint64_t sample(gw_policy *p, gw_cost c, unsigned slow) {
    return gw_pick(p,c,1,30,GW_STEP,slow,0,0.50f,26.4);
}
int main(void) {
    gw_cost c = {41, 405000000, 300000000, 60};  // 2.7 ms CPU per frame
    assert(!gw_delta(0, 20, 150, 25));
    assert(!gw_delta(21, 20, 150, 25));
    assert(!gw_delta(1, 20, 300, 25));
    assert(!gw_delta(1, 2000000, 150, 25));
    assert(gw_delta(1, 20, 150, 25) == 19);
    assert(gw_delta(1, 20, 30, 25) == 19);
    assert(!gw_delta(1, 20, 60, 25));
    assert(gw_overlap(5000000,100,1000100));
    assert(!gw_overlap(5000000,100,1000099));
    assert(gw_overlap(10000000,100,1000100));
    assert(!gw_overlap(11000000,100,1000100));
    assert(!gw_overlap(2100000,100,500099));
    assert(!gw_overlap(40000000,100,10000100));
    assert(!gw_overlap(5000000,0,1000100));
    assert(!gw_overlap(5000000,100,6000100));
    assert(!gw_supported(4,4,1,3000) && gw_supported(4,4,2,2000));
    assert(!gw_supported(9,2,2,2000) && !gw_supported(2,3,2,2000));
    assert(!gw_supported(4,1,2,2000));
    assert(gw_supported(16,8,2,2000));  // eight unobserved signals
    assert(!gw_supported(16,8,2,1999));
    assert(!gw_supported(16,3,2,4000));
    assert(!gw_supported(20,17,2,4000));
    assert(gw_supported(12,13,5,2500)); // a signal across a snapshot
    assert(!gw_supported(12,14,5,2500));
    assert(gw_strong(5000000,2000000,1000000));
    assert(!gw_strong(5000000,2000000,2000000)); // actual guest blocking
    assert(!gw_strong(548000000,250000000,0)); // load or pause
    assert(!gw_strong(5000000,0,0));
    assert(!gw_supported(60,38,3,6000));
    assert(gw_bursts(60,38,3,6000,3));
    assert(!gw_bursts(60,38,3,5999,3));
    assert(!gw_bursts(60,38,3,6000,2));
    assert(!gw_bursts(60,38,3,6000,4));
    assert(!gw_bursts(60,14,3,6000,3));
    assert(!gw_bursts(60,61,3,6000,3));
    assert(gw_eligible((gw_cost){41,60000000,30000000,3},30));
    assert(!gw_eligible((gw_cost){41,60000000,30000000,2},30));
    gw_cost boundary = {42, 300000000, 150000000, 12};
    assert(gw_eligible(boundary,150));
    --boundary.cpu_ns;
    assert(!gw_eligible(boundary,150));
    assert(!gw_recurrent(1,4) && gw_recurrent(2,6) && gw_recurrent(3,12));
    assert(!gw_recurrent(4,17) && gw_recurrent(5,17));
    assert(!gw_stalled(3,100000002) && gw_stalled(3,100000003));
    assert(gw_stalled(5,UINT64_C(1268930000)));
    gw_cost rival = {42, 495000000, 375000000, 50};
    gw_cost focused = gw_rank(c,15,80000000);
    assert(focused.wake_ns==230000000 && focused.id==c.id && focused.cpu_ns==c.cpu_ns);
    assert(gw_prefer(focused,gw_rank(rival,15,20000000),0));
    assert(!gw_prefer(focused,gw_rank(rival,15,80000000),0));
    assert(gw_prefer(c,rival,41) && !gw_prefer(rival,c,41));
    assert(!gw_prefer(c,rival,0) && gw_prefer(rival,c,0));
    ++rival.wake_ns;
    assert(!gw_prefer(c,rival,41) && gw_prefer(rival,c,41));
    gw_policy close = {.last=41,.streak=1};
    rival.wake_ns = 450000000;
    assert(gw_bridge(&close,c,rival,2,3));
    assert(!gw_bridge(&close,c,rival,1,3));
    assert(!gw_bridge(&close,c,rival,0,0));
    assert(!gw_bridge(&close,(gw_cost){0},rival,2,3));
    assert(!gw_bridge(&close,rival,c,2,3));
    ++rival.wake_ns;
    assert(!gw_bridge(&close,c,rival,2,3));
    close.bridged = 1;
    --rival.wake_ns;
    assert(!gw_bridge(&close,c,rival,2,3));
    gw_policy p = {0};
    assert(!sample(&p,c,20) && sample(&p,c,20) == 41);
    assert(sample(&p,c,17) == 41 && sample(&p,c,19) == 41);
    assert(sample(&p,c,19) == 41 && !sample(&p,c,18) && p.cooldown == GW_COOLDOWN);
    assert(GW_COOLDOWN*GW_STEP == 900);
    for (int i = 0; i < GW_COOLDOWN; ++i) assert(!sample(&p,c,20));
    assert(!sample(&p,c,20) && sample(&p,c,20) == 41);
    ++c.id;
    assert(!sample(&p,c,20) && sample(&p,c,20) == 42);
    assert(!sample(&p,c,2));
    gw_cost weak = c; weak.cpu_ns = 2000000;
    assert(!sample(&p,weak,21) && !sample(&p,weak,20));
    weak = c; weak.wakes = 1;
    assert(!sample(&p,weak,21) && !sample(&p,weak,20));
    weak = c; weak.wake_ns = 2000000;
    assert(!sample(&p,weak,21) && !sample(&p,weak,20));
#define REFUSE(on,cap,n,th,h,gpu) do { \
    assert(!sample(&p,c,20)); \
    assert(!gw_pick(&p,c,on,cap,n,20,th,h,gpu) && !p.last); \
} while (0)
    REFUSE(0,30,30,0,0.5f,22);
    REFUSE(1,60,30,0,0.5f,22);
    REFUSE(1,0,30,0,0.5f,22);
    REFUSE(1,30,28,0,0.5f,22);
    REFUSE(1,30,30,-1,-1,22);
    REFUSE(1,30,30,2,0.5f,22);
    REFUSE(1,30,30,1,-1,22);
    REFUSE(1,30,30,0,0.85f,22);
    REFUSE(1,30,30,0,NAN,22);
    REFUSE(1,30,30,0,0.5f,-1);
    REFUSE(1,30,30,0,0.5f,0);
    REFUSE(1,30,30,0,0.5f,NAN);
    REFUSE(1,30,30,0,0.5f,30.0);
    REFUSE(1,30,30,0,0.5f,31.5);
    assert(!sample(&p,c,20) && gw_pick(&p,c,1,30,30,20,0,-1,26.0) == 42);
    assert(!sample(&p,c,23) && p.cooldown==GW_COOLDOWN);
    // A high initial reference from a busy scene must expire even if
    // every trial passes. Qualify again on the new, lower baseline.
    p = (gw_policy){0};
    assert(!sample(&p,c,26) && sample(&p,c,28)==42 && p.reference==54);
    for (int i=0;i<5;++i) assert(sample(&p,c,17)==42);
    assert(p.pairs==2 && !sample(&p,c,17));
    assert(!p.last && !p.reference && !p.cooldown && !p.pairs);
    assert(!sample(&p,c,17) && sample(&p,c,17)==42 && p.reference==34);
    assert(sample(&p,c,17)==42 && !sample(&p,c,17) && p.cooldown==GW_COOLDOWN);
    // The 40 cap runs the same trial: two reference windows, then the
    // pair comparison keeps or cools down exactly as at 30.
    p = (gw_policy){0};
    assert(gw_cap_allowed(30) && gw_cap_allowed(40));
    assert(!gw_cap_allowed(0) && !gw_cap_allowed(60));
    assert(!gw_pick(&p,c,1,40,GW_STEP,20,0,0.5f,22) && p.streak == 1);
    assert(gw_pick(&p,c,1,40,GW_STEP,20,0,0.5f,22) == 42 && p.reference == 40);
    assert(gw_pick(&p,c,1,40,GW_STEP,10,0,0.5f,22) == 42);
    assert(gw_pick(&p,c,1,40,GW_STEP,10,0,0.5f,22) == 42 && p.pairs == 1);
    // Switching caps mid-trial still resets to the normal set.
    assert(!gw_pick(&p,c,1,30,GW_STEP,10,0,0.5f,22) || p.last == 42);
    puts("PASS: worker attribution, thermal gates, repeated pressure and cooldown");
    puts("PASS: extra-core trial allowed at the 40 cap, refused elsewhere");
    return 0;
}
