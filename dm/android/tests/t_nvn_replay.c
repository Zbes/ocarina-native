#include <assert.h>
#include <stdio.h>
#include "../../gfx/nvn/nvn_replay_stats.h"

int main(void) {
    nq_replay_stats s = {0};
    nq_replay_window report;
    assert(!nq_replay_finish(&s, 0, 1000, 800, 950, &report));   // no previous boundary
    s.frame.commands = 99999;
    assert(!nq_replay_finish(&s, 2, 50000, 1200, 45000, &report));   // suspend
    assert(!nq_replay_finish(&s, 2, 51000, 0, 50500, &report));      // queued before suspend
    assert(!nq_replay_finish(&s, 2, 52000, 51000, 50900, &report));   // broken clock
    for (unsigned i = 0; i < 296; ++i) {
        uint64_t end = s.end + 1000;
        assert(!s.frame.commands && !s.frame.empty);
        s.frame = (nq_replay_frame){.commands=450, .commands_cpu=400,
                                    .present=100, .present_cpu=32, .pace=270, .pace_cpu=5,
                                    .empty=80, .blocked=35};
        int ready = nq_replay_finish(&s, 2, end, end - 700 - i, end - 400, &report);
        assert(ready == (i == 295));
    }
    assert(report.samples == 296 && report.missed == 4 && report.elapsed == 296000);
    assert(report.sum.commands == 296 * 450 && report.sum.commands_cpu == 296 * 400);
    assert(report.sum.present == 296 * 100 && report.sum.present_cpu == 296 * 32);
    assert(report.sum.pace == 296 * 270 && report.sum.pace_cpu == 296 * 5);
    assert(report.sum.empty == 296 * 80 && report.sum.blocked == 296 * 35);
    assert(report.queue_age == (300 + 595) * 148 && report.queue_peak == 595);
    assert(!s.window.samples && !s.window.missed && !s.window.queue_peak);
    assert(nq_offcpu(report.sum.commands, report.sum.commands_cpu) == 296 * 50);
    assert(nq_offcpu(10, 11) == 0);
    // Work queued during the previous interval is valid. Age can exceed
    // this interval when the presenter gets ahead of replay.
    uint64_t now = s.end + 1000;
    assert(!nq_replay_finish(&s, 2, now, now - 3000, now - 200, &report));
    assert(s.window.samples == 1 && s.window.queue_age == 2800);
    puts("PASS: replay CPU, queue waits, backlog age, pacing and suspend boundaries");
}
