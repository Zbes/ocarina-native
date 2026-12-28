#include <assert.h>
#include <stdio.h>
#include "../../gfx/nvn/nvn_submit_stats.h"

int main(void) {
    nq_submit_stats s = {0}, out = {0};
    assert(!nq_submit_sample(&s, 20, 3, 4, 2, &out));
    assert(!nq_submit_sample(&s, 19, 1, 2, 1, &out));
    for (unsigned i = 0; i < 300; ++i)
        assert(!nq_submit_sample(&s, 20+i, i, 8, 3, &out));
    assert(nq_submit_sample(&s, 320, 1000, 2000, 100, &out));
    assert(out.first == 20 && out.calls == 302 && out.cpu_ns == 903);
    assert(out.wait_ns == 4 + 299 * 150 && out.wall_ns == 2406);
    assert(out.wait_peak_ns == 299 && out.wall_peak_ns == 8);
    assert(s.first == 320 && s.calls == 1 && s.cpu_ns == 100);
    assert(!nq_submit_sample(&s, 319, 0, 0, 0, &out));
    assert(nq_submit_sample(&s, 2222, 0, 0, 0, &out));
    assert(out.calls == 2 && out.wait_peak_ns == 1000 && out.wall_peak_ns == 2000);
    assert(s.calls == 1 && !s.wait_peak_ns && !s.wall_peak_ns);
    puts("PASS: Android submission timing, late callers and window boundaries");
}
