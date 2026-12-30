#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../../host/worker_policy.h"

static uint64_t sample(gw_policy *p, gw_cost c, unsigned slow) {
    return gw_pick(p,c,1,30,150,slow,0,0.50f,26.4);
}
int main(void) {
    gw_cost c = {41, 1100000000, 300000000, 60};
    assert(!gw_delta(0, 20, 150, 25));
    assert(!gw_delta(21, 20, 150, 25));
    assert(!gw_delta(1, 20, 300, 25));
    assert(!gw_delta(1, 2000000, 150, 25));
    assert(gw_delta(1, 20, 150, 25) == 19);
    gw_policy p = {0};
    assert(!sample(&p,c,20) && sample(&p,c,20) == 41);
    assert(sample(&p,c,17) == 41 && sample(&p,c,16) == 41);
    assert(sample(&p,c,22) == 41 && !sample(&p,c,18) && p.cooldown == 6);
    for (int i = 0; i < 6; ++i) assert(!sample(&p,c,20));
    assert(!sample(&p,c,20) && sample(&p,c,20) == 41);
    ++c.id;
    assert(!sample(&p,c,20) && sample(&p,c,20) == 42);
    assert(!sample(&p,c,5));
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
    REFUSE(0,30,150,0,0.5f,22);
    REFUSE(1,40,150,0,0.5f,22);
    REFUSE(1,30,140,0,0.5f,22);
    REFUSE(1,30,150,-1,-1,22);
    REFUSE(1,30,150,2,0.5f,22);
    REFUSE(1,30,150,1,-1,22);
    REFUSE(1,30,150,0,0.85f,22);
    REFUSE(1,30,150,0,NAN,22);
    REFUSE(1,30,150,0,0.5f,-1);
    REFUSE(1,30,150,0,0.5f,31.5);
    assert(!sample(&p,c,20) && gw_pick(&p,c,1,30,150,20,0,-1,26.0) == 42);
    puts("PASS: worker attribution, thermal gates, repeated pressure and cooldown");
    return 0;
}
