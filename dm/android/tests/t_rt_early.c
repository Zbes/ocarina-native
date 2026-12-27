// Exercise the production decision with a fake chunk, queues and submission gate.
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#define LOG(...) ((void)printf(__VA_ARGS__))
enum { EARLY_DRAWS = 48 };
static struct { int ndraw; } chunk, *C;
static uint64_t g_rq_subs_queued;
static _Atomic uint64_t g_rq_subs_done, g_q_subs, g_q_done;
static int permit, keep, normal, early, emitted;
static int rt_keep_on(void) { return keep; }
static int mid_cut(int mark) { return C && C->ndraw >= mark && permit; }
static void flush(void) { normal++; }
static uint64_t chunk_submit(uint64_t fence) {
    assert(fence == 0);
    early++;
    return emitted;
}
#include "../gfx_vk_rt_early.inc"

int main(void) {
    uint64_t checks = 0, idle = 0, cuts = 0;
    for (int enabled = 0; enabled <= 1; ++enabled) {
        if (enabled) assert(unsetenv("DM_VK_RT_EARLY") == 0);
        else assert(setenv("DM_VK_RT_EARLY", "0", 1) == 0);
        g_rt_early_mode = -1;
        for (int draws = -1; draws <= 80; ++draws) {
            C = draws < 0 ? NULL : &chunk;
            chunk.ndraw = draws;
            for (int flags = 0; flags < 256; ++flags) {
                int had_pass = flags & 1, same = flags & 2;
                keep = flags & 4;
                permit = flags & 8;
                emitted = !!(flags & 16);
                // No recorder (both zero), drained, and pending submissions.
                g_rq_subs_done = flags & 32 ? 7 : 0;
                g_rq_subs_queued = g_rq_subs_done + !!(flags & 64);
                g_q_done = 12;
                g_q_subs = 12 + !!(flags & 128);
                normal = early = 0;
                rt_submit_if_needed(had_pass, same);
                int check = enabled && had_pass && !same && keep && draws >= 32 && draws < 48;
                int empty = check && !(flags & (64 | 128));
                assert(normal == (!same && permit && draws >= 48));
                assert(early == (empty && permit));
                checks += check;
                idle += empty;
                cuts += empty && permit && emitted;
            }
        }
    }
    assert(checks && idle && cuts);
    assert(g_rt_early_checks == checks && g_rt_early_idle == idle && g_rt_early_cuts == cuts);
    rt_early_stat(300);
    puts(" RT early cut checks passed");
    return 0;
}
