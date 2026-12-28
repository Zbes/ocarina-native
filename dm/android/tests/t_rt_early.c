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
static _Atomic uint64_t g_rq_subs_done, g_q_subs, g_q_done, g_cur_frame;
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

static void try_rt(int draws, int depth, int expected) {
    C = &chunk;
    C->ndraw = draws;
    g_q_done = 15;
    g_q_subs = 15 + depth;
    int e = early;
    rt_submit_if_needed(1, 0);
    assert(early == e + expected);
}

static void test_gap(void) {
    rt_gap_sample sample = {0};
    keep = permit = emitted = 1;
    g_rq_subs_queued = g_rq_subs_done = 100;
    assert(unsetenv("DM_VK_SAFE") == 0);
    assert(unsetenv("DM_VK_RT_EARLY") == 0);
    assert(unsetenv("DM_VK_RT_GAP") == 0);
    g_rt_early_mode = -1;
    g_cur_frame = 18;
    rt_gap_note(&sample, 17, 250000);
    rt_gap_note(&sample, 18, 249999);
    rt_gap_note(&sample, 18, 4000000);
    rt_gap_note(&sample, 18, 250000);
    assert(!rt_gap_active(18));
    try_rt(31, 0, 0);
    rt_gap_note(&sample, 18, 3999999);
    assert(rt_gap_active(18) && rt_gap_active(21));
    assert(!rt_gap_active(17) && !rt_gap_active(22));
    try_rt(23, 0, 0);
    try_rt(24, 1, 0);
    try_rt(32, 2, 0);
    try_rt(32, -1, 0);
    g_rq_subs_queued++;
    try_rt(32, 1, 0);
    g_rq_subs_done++;
    permit = 0;
    try_rt(32, 1, 0);
    permit = 1;
    emitted = 0;
    try_rt(24, 0, 1);
    assert(!g_rt_gap_used);
    emitted = 1;
    try_rt(24, 0, 1);
    try_rt(47, 1, 1);
    try_rt(31, 0, 0);
    try_rt(32, 0, 1);   // original rule is independent of the budget
    assert(g_rt_gap_empty == 1 && g_rt_gap_one == 1 && g_rt_gap_capped == 1);
    g_cur_frame = 19;
    try_rt(32, 1, 1);
    g_cur_frame = 22;
    try_rt(32, 1, 0);
    rt_gap_note(&sample, 22, 300000);
    rt_gap_note(&sample, 22, 300000);
    C->ndraw = 32;
    early = 0;
    rt_submit_if_needed(0, 0);
    rt_submit_if_needed(1, 1);
    assert(!early);
    assert(setenv("DM_VK_RT_GAP", "0", 1) == 0);
    g_rt_early_mode = -1;
    try_rt(32, 1, 0);
    try_rt(24, 0, 0);
    try_rt(32, 0, 1);
    assert(unsetenv("DM_VK_RT_GAP") == 0);
    assert(setenv("DM_VK_SAFE", "1", 1) == 0);
    g_rt_early_mode = -1;
    try_rt(32, 1, 0);
    assert(unsetenv("DM_VK_SAFE") == 0);
    assert(setenv("DM_VK_RT_EARLY", "0", 1) == 0);
    g_rt_early_mode = -1;
    try_rt(32, 1, 0);
    try_rt(32, 0, 0);
    puts("PASS: GPU gap thresholds, stale timestamps, recorder backlog, budget and opt-outs");
}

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
    test_gap();
    rt_early_stat(300);
    puts(" RT early cut checks passed");
    return 0;
}
