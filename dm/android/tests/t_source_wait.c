#include <assert.h>
#include <stdio.h>
#include "../wb_filter.h"
typedef struct { wb_filter wf; int wf_posts; wb_filter post_filter; } chunk;
#include "../source_wait.h"

int main(void) {
    rd_rng r[2];
    assert(source_wait_span(0x10010, 32, 256, 4, 2048, 3, &r[0]));
    assert(r[0].lo == 0x10010 && r[0].hi == 0x11330);
    assert(!source_wait_span(0, 1, 1, 1, 1, 1, &r[1]));
    assert(!source_wait_span(1, 1, 1, 0, 1, 1, &r[1]));
    assert(!source_wait_span(UINTPTR_MAX - 1, 2, 2, 1, 2, 1, &r[1]));
    assert(!source_wait_span(1, 1, SIZE_MAX, 3, 8, 1, &r[1]));
    assert(!source_wait_span(1, 1, 8, 3, SIZE_MAX, 2, &r[1]));
    assert(source_wait_span(0x40010, 4, 4, 1, 4, 1, &r[1]));
    chunk a[4] = {0};
    chunk *fifo[] = {&a[0], &a[1], &a[2], &a[3]};
    for (int i = 0; i < 4; ++i) wbf_reset(&a[i].wf, WBF_WIDE);
    assert(!source_wait_prefix(fifo, 4, r, 2));
    wbf_add(&a[0].wf, r[0].hi - 1, r[0].hi);
    wbf_add(&a[1].wf, 0x20000, 0x20010);
    wbf_add(&a[2].wf, r[1].lo, r[1].hi);
    wbf_add(&a[3].wf, 0x50000, 0x50010);
    assert(source_wait_prefix(fifo, 4, r, 1) == 1);
    assert(source_wait_prefix(fifo, 4, r, 2) == 3);
    assert(source_wait_prefix(fifo + 1, 3, r, 1) == 0);
    wbf_add(&a[1].wf, r[0].lo, r[0].hi);
    assert(source_wait_prefix(fifo, 4, r, 1) == 2);
    a[3].wf_posts = 1;
    assert(source_wait_prefix(fifo, 4, r, 2) == -1);
    a[3].wf_posts = 0;
    a[3].wf.ok = 0;
    assert(source_wait_prefix(fifo, 4, r, 2) == -1);
    r[0].hi = 0;
    assert(source_wait_prefix(fifo, 3, r, 1) == -1);
    assert(source_wait_prefix(fifo, 3, r, 3) == -1);
    // A large unaligned source is split without losing either end or
    // the byte on either side of an interior granule boundary.
    uintptr_t lo = 0x8000f, hi = 0x420005;
    rd_rng wide = {lo,hi};
    for (int i = 0; i < 4; ++i) {
        wbf_reset(&a[i].wf, WBF_WIDE);
        a[i].wf_posts = 0;
    }
    assert(!source_wait_prefix(fifo,4,&wide,1));
    assert(source_may(&a[0].wf,1,UINTPTR_MAX));
    for (uintptr_t g = lo >> WBF_SH; g <= ((hi - 1) >> WBF_SH); ++g) {
        uintptr_t at = g << WBF_SH;
        if (at < lo) at = lo;
        wbf_reset(&a[2].wf,WBF_WIDE);
        wbf_add(&a[2].wf,at,at+1);
        assert(source_wait_prefix(fifo,4,&wide,1)==3);
    }
    wbf_reset(&a[2].wf,WBF_WIDE);
    wbf_reset(&a[1].post_filter,0);
    a[1].wf_posts=2;
    assert(source_post_add(&a[1].post_filter,1,lo-1));
    assert(source_wait_prefix(fifo,4,&wide,1)==2);
    wbf_reset(&a[3].post_filter,0);
    a[3].wf_posts=2;
    assert(source_post_add(&a[3].post_filter,4,hi-1));
    assert(source_wait_prefix(fifo,4,&wide,1)==4);
    assert(!source_post_add(&a[3].post_filter,0,lo));
    assert(!source_post_add(&a[3].post_filter,5,lo));
    assert(!source_post_add(&a[3].post_filter,2,UINTPTR_MAX-8));
    assert(!source_post_add(&a[3].post_filter,1,0));
    puts("PASS: pitched upload bounds, FIFO dependencies and conservative fallbacks");
    return 0;
}
