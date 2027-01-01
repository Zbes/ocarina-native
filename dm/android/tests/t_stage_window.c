// cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_stage_window.c -lm -o /tmp/t_stage_window
#include <assert.h>
#include <string.h>
#include "../stage_window.h"

static sw_acc a, total;
static uint32_t hist[SW_FRAME_BINS];

static void window(int over, int missing, unsigned stages, const char *expected) {
    memset(&a, 0, sizeof a);
    memset(hist, 0, sizeof hist);
    for (int i = 0; i < 100; ++i) {
        double st[] = {13.0, 18.0, 22.0, 1000.0 / 30.0};
        if (i < over) for (int k = 0; k < 3; k++) if ((stages >> k) & 1) st[k] = 34.0;
        if (i >= 100 - missing) st[2] = i & 1 ? 0.0 : -1.0;
        double frame = i < 2 ? 400.0 : i < 10 ? 42.0 : 33.33;
        hist[(int)(frame * 4)]++;
        sw_add(&a, frame, st);
    }
    assert(!strcmp(sw_pressure30(&a), expected));
    assert(a.valid[2] == 100u - (unsigned)missing && a.below == 10 && a.hitch == 2);
    assert(sw_quantile(hist, SW_FRAME_BINS, a.n, 0.95) == 42.125);
    assert(sw_quantile(hist, SW_FRAME_BINS, a.n, 0.99) == 400.125);
    assert(sw_pct(&a, 2, 0.5) == (missing == 100 ? -1.0 : 22.125));
    sw_merge(&total, &a);
}

int main(void) {
    sw_pending pending={0};
    sw_pair_counts pairs={0};
    sw_remember(&pending,0,50,46,40,1000.0/30);
    sw_remember(&pending,1,50,46,40,1000.0/30);
    sw_remember(&pending,2,50,18,40,1000.0/30);
    sw_remember(&pending,3,55,36,40,1000.0/30);
    sw_remember(&pending,4,42,18,40,1000.0/30);
    sw_remember(&pending,5,33,17,10,1000.0/30);
    sw_pair(&pending,&pairs,1,41);
    sw_pair(&pending,&pairs,0,20);
    sw_pair(&pending,&pairs,3,24);
    sw_pair(&pending,&pairs,2,39);
    sw_pair(&pending,&pairs,4,23);
    assert(pairs.matched==5 && pairs.slow==4 && pairs.game==1 && pairs.gpu==1);
    assert(pairs.both==1 && pairs.neither==1 && !pairs.missing);
    // The host split reclassifies the old neither as host_only here.
    assert(pairs.game_host==1 && pairs.gpu_host==1 && pairs.all_three==1);
    assert(pairs.host_only==1 && !pairs.neither_host && !pairs.host_unknown);
    sw_pair(&pending,&pairs,1,35);
    sw_remember(&pending,6,51,45,10,1000.0/30);
    sw_pair(&pending,&pairs,5,-1);
    sw_remember(&pending,7,49,44,10,1000.0/30);
    sw_remember(&pending,7+SW_MATCH_N,52,19,10,1000.0/30);
    sw_pair(&pending,&pairs,6,19);
    sw_pair(&pending,&pairs,6+SW_MATCH_N,41);
    assert(pairs.missing==3 && pairs.matched==6 && pairs.gpu==2 && pairs.game==1);
    assert(pairs.gpu_noh==1);
    // Host at/under budget and a missing host reading stay separate.
    sw_remember(&pending,100,50,18,10,1000.0/30);
    sw_pair(&pending,&pairs,99,20);
    sw_remember(&pending,101,50,46,0,1000.0/30);
    sw_pair(&pending,&pairs,100,20);
    sw_remember(&pending,102,50,46,10,1000.0/30);
    sw_pair(&pending,&pairs,101,41);
    sw_remember(&pending,103,50,46,10,1000.0/30);
    sw_pair(&pending,&pairs,102,20);
    assert(pairs.neither_host==1 && pairs.host_unknown==1);
    assert(pairs.both_noh==1 && pairs.game_noh==1);
    unsigned split=pairs.neither_host+pairs.host_only+pairs.game_noh+pairs.gpu_noh+
                   pairs.both_noh+pairs.game_host+pairs.gpu_host+pairs.all_three+
                   pairs.host_unknown;
    assert(split==pairs.slow);
    // Cap-relative buckets: at a 40 fps hold (25 ms) a 40 ms frame with
    // every stage under the hold but summing past it is chain_only and
    // borrow_shadow, and cap_slow; a stage over the hold is neither.
    {
        sw_pending p2={0}; sw_pair_counts c2={0};
        sw_remember(&p2,1,40,14,13,25);
        sw_pair(&p2,&c2,0,15);
        sw_remember(&p2,2,40,26,13,25);
        sw_pair(&p2,&c2,1,15);
        sw_remember(&p2,3,26,10,9,25);
        sw_pair(&p2,&c2,2,8);
        assert(c2.cap_slow==2 && c2.cap_neither==2 && c2.chain_only==2);
        assert(c2.borrow_shadow==2 && c2.borrow_ms==16.0);
    }
    memset(&pending,0,sizeof pending);
    sw_pair(&pending,&pairs,8,50);
    assert(pairs.missing==4 && pairs.slow==9);
    puts("PASS: matched NVN producer and GPU frame IDs, late, overwritten and missing samples");
    sw_cursor c = {0};
    assert(!sw_sample_due(&c, 25) && !sw_sample_due(&c, 32));
    assert(sw_sample_due(&c, 33) && !sw_sample_due(&c, 33));
    assert(sw_sample_due(&c, 34) && !sw_sample_due(&c, 0));
    assert(sw_sample_due(&c, 8));
    c.active = 0;
    assert(!sw_sample_due(&c, 1500) && sw_sample_due(&c, 1508));

    assert(!sw_covered(&a));
    window(5, 0, 7, "none");
    window(6, 0, 1, "game");
    window(6, 0, 2, "host");
    window(6, 10, 4, "gpu");
    window(6, 0, 6, "multiple");
    window(6, 11, 2, "unknown");
    window(6, 100, 1, "unknown");
    assert(total.n == 700 && total.valid[2] == 579 && total.hitch == 14);
    assert(sw_pct(&total, 2, 0.5) == 22.125);
    char line[640];
    sw_summary(&a, hist, line, sizeof line);
    assert(strstr(line, "gpu_p95_ms=-1.00") && strstr(line, "pressure30=unknown"));
    assert(strstr(line, "thermal_max=") && strlen(line) < sizeof line - 1);
    assert(!strchr(line, '/') && !strchr(line, '\\'));
    printf("[perf] %s\n", line);

    double invalid[] = {NAN, -1, INFINITY, 33};
    sw_add(&a, 33, invalid);
    assert(a.valid[0] == 100 && a.valid[1] == 100 && a.valid[2] == 0);
    puts("PASS: stage window coverage, unique GPU samples, percentiles, pressure and merge");
    return 0;
}
