#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../fg_load.h"

// Source and GPU times in milliseconds. The guard sees only original
// frames. Generated pairs are reported by the presenter as in fg_begin.
static double gpu;
static int fast=1;
static double sample(void) { return gpu; }
static int interval(fg_load *s, uint64_t ns) {
    if (!s->hold) ++s->pairs;
    return fg_load_tick_mode(s,1,s->serial+1,s->last+ns,sample,fast);
}
static int window(fg_load *s, double source, double busy) {
    gpu=busy;
    while (s->settle) interval(s,33333333);
    for (int k=0;k<FG_LOAD_WINDOW;k++)
        interval(s,(uint64_t)(source*1e6+0.5));
    return s->hold;
}
static void recover(fg_load *s) {
    for (int k=0;k<3;k++) assert(!window(s,33.3,25));
    assert(!s->bypass);
}

static void check_room(void) {
    fg_load s={0};
    assert(!fg_load_tick(&s,1,1,1000000000,sample));
    fg_load start=s;
    assert(!window(&s,36.47,30.4));
    assert(!window(&s,37.05,29.81));
    assert(s.reason && !strcmp(s.reason,"gpu_room") && !s.bypass && !s.settle);
    for (int i=0;i<4;i++) assert(!window(&s,37.05,29.81) && !s.reason);
    // Sudden pressure can still start a real probe.
    assert(!window(&s,37,31));
    assert(window(&s,37,31));
    // 1.9.8: a recovered source with the GPU under 31 ms resumes after
    // two windows, saturated trial or not (the old test needed four).
    assert(window(&s,33.5,29.5));
    assert(!window(&s,33.5,29.6));
    assert(s.bypass && s.settle==2 && !strcmp(s.reason,"gpu_recovered"));
    // DM_VK_FG_HOLD_RELAX=0 (no_relax) keeps the old timing.
    s=start; s.no_relax=1;
    assert(!window(&s,37,31));
    assert(window(&s,37,31));
    assert(window(&s,33.5,29.5));
    assert(window(&s,33.5,29.6)); // renewed pressure resets the counter
    assert(window(&s,33.5,29.4));
    assert(!window(&s,33.5,29.4));
    assert(s.bypass && s.settle==2 && !strcmp(s.reason,"gpu_recovered"));
    s=start;
    assert(!window(&s,37,32));
    assert(window(&s,37,32));
    // 1.9.8: a saturated trial (32 ms) no longer preserves the hold
    // once the source and GPU recover.
    assert(window(&s,33.5,29.4));
    assert(!window(&s,33.5,29.4) && !strcmp(s.reason,"gpu_recovered"));
    s=start;
    assert(!window(&s,37,32));
    assert(window(&s,37,32));
    for (int i=0;i<4;i++) assert(window(&s,33.5,32));
    assert(!window(&s,33.5,-1) && !strcmp(s.reason,"no_sample"));
    // Legacy policy remains independently selectable.
    fast=0;
    s=start;
    assert(!window(&s,36.47,30.4));
    assert(window(&s,37.05,29.81));
    for (int i=0;i<4;i++) assert(window(&s,33.5,29.4));
    assert(window(&s,33.5,25));
    assert(!window(&s,33.5,25));
    fast=1;
    puts("PASS: adaptive FG checks GPU room, recovery, renewed pressure and opt-out");
}

static void check_pressure_episode(void) {
    fg_load start={0};
    assert(!fg_load_tick(&start,1,1,1000000000,sample));
    // Reproduce a near recovery with two equal pressure samples at the
    // recorded mean. Check both limits and conversion to a genuine gain.
    fg_load s=start;
    assert(!window(&s,41.30,32.99));
    assert(window(&s,41.30,32.99));
    fg_load trial=s;
    assert(window(&s,35.65,27.94));
    assert(s.near_windows==1 && !strcmp(s.reason,"near_check"));
    fg_load partial=s;
    assert(window(&s,36.5,28) && !strcmp(s.reason,"near_gain"));
    assert(!window(&s,35.65,27.94) && !strcmp(s.reason,"near_limit"));
    assert(s.bypass && !s.recent.failed_at);
    s=partial;
    assert(window(&s,34.2,29) && s.helped);
    // 1.9.8: that window already counts as recovered, so one cool
    // window after it resumes.
    assert(!window(&s,34.2,26) && !strcmp(s.reason,"headroom"));
    s=partial;
    assert(!window(&s,40.9,29) && !s.recent.failed_at);
    s=trial;
    assert(!window(&s,35.65,31.0)); // insufficient GPU relief
    s=trial;
    assert(!window(&s,35.65,-1)); // missing timestamps
    s=trial;
    assert(!window(&s,36.51,27));
    s=trial;
    fast=0;
    assert(!window(&s,35.65,27.94) && !strcmp(s.reason,"no_gain"));
    fast=1;

    // Strong but falling GPU pressure is not a reason to start a hold.
    s=start;
    assert(!window(&s,38,33));
    assert(!window(&s,38,29) && !strcmp(s.reason,"gpu_room"));
    // The source actually got slower without interpolation. Do not
    // duplicate that probe at the same pressure after a short recovery.
    assert(!window(&s,37.38,32.74));
    assert(window(&s,37.38,32.74));
    assert(!window(&s,38.24,30.82) && !strcmp(s.reason,"no_gain"));
    assert(s.recent.failed_at && s.bypass);
    fg_load failed=s;
    recover(&s);
    assert(!window(&s,37.38,33.5));
    assert(!window(&s,37.38,33.5) && !strcmp(s.reason,"repeat_load"));
    assert(!window(&s,37.38,34.5));
    assert(window(&s,37.38,34.5) && !strcmp(s.reason,"trial"));

    // A worse scene can arrive before any quiet one. One spike does
    // not cancel bypass. A second failure raises the bar for retrying.
    s=failed;
    assert(!window(&s,42,35));
    assert(!window(&s,42,30));
    assert(!window(&s,42,35));
    assert(window(&s,42,35) && !strcmp(s.reason,"gpu_retry"));
    assert(!s.bypass && s.baseline_ms==42.0 && s.trial_gpu==35.0);
    assert(!window(&s,42,35));
    for (int i=0;i<20;i++) assert(!window(&s,42,35) && s.bypass);
    fast=0;
    s=failed;
    for (int i=0;i<5;i++) assert(!window(&s,42,35) && s.bypass);
    fast=1;
    puts("PASS: bounded near recovery, falling load, failed probe memory and GPU retry");
}

int main(void) {
    check_room();
    check_pressure_episode();
    fg_load s={0};
    assert(!fg_load_tick(&s,1,1,1000000000,sample));
    assert(!window(&s,38.96,30.2));
    assert(window(&s,43.20,30.69));
    assert(!window(&s,39.56,31.63));
    assert(s.recent.failed_at && s.bypass && !strcmp(s.reason,"no_gain"));
    recover(&s);
    // Quiet sections and skipped frames must not cause repeated probing.
    for (int i=0;i<80;i++) assert(!window(&s,33.33,24));
    assert(!interval(&s,125000000));
    assert(!window(&s,36.25,28.8));
    assert(!window(&s,37.49,29.43));
    assert(s.reason && !strcmp(s.reason,"repeat_load") && !s.settle);
    for (int i=0;i<65;i++) assert(!window(&s,33.33,24));
    assert(!window(&s,37.23,30.7));
    assert(!window(&s,40.27,31.66));
    // No carry-over to a new window or a stronger GPU-bound event.
    fg_load fresh=s;
    assert(!fg_load_tick(&fresh,0,fresh.serial+1,fresh.last+35000000,sample));
    assert(!fresh.recent.failed_at);
    assert(!window(&s,38,34));
    assert(window(&s,39,34));
    assert(window(&s,33.34,25));
    assert(!window(&s,33.34,25) && !s.recent.failed_at);
    recover(&s);
    assert(!window(&s,38,31));
    assert(window(&s,39,31));
    assert(!window(&s,39,29));
    recover(&s);
    // A narrow source/GPU gap is enough to retry below 33 ms.
    assert(!window(&s,36,31.5));
    assert(!window(&s,36,31.5));
    assert(!window(&s,36,32.5));
    assert(window(&s,36,32.5));
    puts("PASS: adaptive FG suppresses repeated no-gain probes and protects GPU-bound scenes");
    return 0;
}
