// cc -std=c11 -Wall -Wextra -Werror tests/t_temporal_probe.c -o /tmp/t_temporal_probe
#include "../temporal_probe.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    oc_tp_probe p = {0};
    oc_tp_stats s = {0};
    assert(!oc_tp_finish(&p, 100, 1280, 720, &s) && p.target == 101);
    assert(oc_tp_matches(&p, 1280, 720, 0));
    assert(oc_tp_matches(&p, 2560, 1440, 1));
    assert(!oc_tp_matches(&p, 1920, 1080, 0));
    assert(!oc_tp_matches(&p, 1280, 720, 32));
    oc_tp_pass(&p, 126, 83, 2);
    oc_tp_pass(&p, 129, 0, 0);
    oc_tp_pass(&p, 0, 78, 8);
    oc_tp_storage(&p, 83);
    oc_tp_storage(&p, 78);
    assert(oc_tp_finish(&p, 101, 1280, 720, &s));
    assert(s.passes == 3 && s.depth == 2 && s.rg == 2 && s.paired == 1);
    assert(s.first_depth_fmt == 126 && s.first_rg_fmt == 83 && s.rg_slots == 10);
    assert(s.cs_rg == 2 && s.first_cs_fmt == 83);
    assert(!oc_tp_finish(&p, 101, 1280, 720, &s));
    assert(!oc_tp_finish(&p, 400, 1280, 720, &s) && p.target == 401);
    oc_tp_pass(&p, 126, 83, 2);
    assert(!oc_tp_finish(&p, 401, 960, 540, &s)); // Size changed.
    assert(p.target == 402 && p.stats.passes == 0);
    oc_tp_storage(&p, 78);
    assert(!oc_tp_finish(&p, 403, 960, 540, &s)); // No network in 402.
    assert(oc_tp_finish(&p, 404, 960, 540, &s));
    assert(!s.passes && !s.rg && !s.depth && !s.cs_rg && !s.rg_slots);
    puts("temporal_probe ok");
    return 0;
}
