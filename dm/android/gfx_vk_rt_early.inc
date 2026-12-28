// Only at a real change of targets that already ended a pass. Keep the
// normal 48-draw rule and the existing mid-pass thresholds intact.
#include "rt_gap.h"
enum { RT_IDLE_DRAWS = 32, RT_GAP_DRAWS = 24, RT_GAP_LIMIT = 2 };
static int g_rt_early_mode = -1, g_rt_gap_mode;   // replay thread
static _Atomic uint64_t g_rt_early_checks, g_rt_early_idle, g_rt_early_cuts;
static _Atomic uint64_t g_rt_gap_empty, g_rt_gap_one, g_rt_gap_capped;
static uint64_t g_rt_gap_frame;
static unsigned g_rt_gap_used;

static inline void rt_submit_if_needed(int had_pass, int same_rt) {
    if (same_rt) return;
    if (!C || C->ndraw >= EARLY_DRAWS) {
        if (mid_cut(EARLY_DRAWS)) flush();
        return;
    }
    // Without RT_KEEP the same bindings can also have ended a pass.
    if (C->ndraw < RT_GAP_DRAWS || !had_pass || !rt_keep_on()) return;
    if (g_rt_early_mode < 0) {
        const char *e = getenv("DM_VK_RT_EARLY");
        g_rt_early_mode = !(e && *e == '0');
        const char *gap = getenv("DM_VK_RT_GAP");
        g_rt_gap_mode = g_rt_early_mode && !(gap && *gap == '0') && !getenv("DM_VK_SAFE");
        LOG("[perf] DM_VK_RT_EARLY=%d (idle RT change mark %d, normal %d) DM_VK_RT_GAP=%d",
            g_rt_early_mode, RT_IDLE_DRAWS, EARLY_DRAWS, g_rt_gap_mode);
    }
    if (!g_rt_early_mode) return;
    int normal = C->ndraw >= RT_IDLE_DRAWS;
    if (normal) atomic_fetch_add_explicit(&g_rt_early_checks, 1, memory_order_relaxed);
    else if (!g_rt_gap_mode) return;
    // Acquire the recorder's publication before testing the GPU queue.
    if (g_rq_subs_queued != atomic_load_explicit(&g_rq_subs_done, memory_order_acquire)) return;
    uint64_t retired = atomic_load_explicit(&g_q_done, memory_order_relaxed);
    uint64_t submitted = atomic_load_explicit(&g_q_subs, memory_order_relaxed);
    if (normal && submitted == retired) {
        atomic_fetch_add_explicit(&g_rt_early_idle, 1, memory_order_relaxed);
        if (mid_cut(RT_IDLE_DRAWS) && chunk_submit(0))
            atomic_fetch_add_explicit(&g_rt_early_cuts, 1, memory_order_relaxed);
        return;
    }
    // With recent evidence of starvation, allow a smaller idle-queue
    // submission, or the normal early size while one chunk is still busy.
    // Neither case cuts a live pass. mid_cut still enforces MID_AHEAD and
    // safe mode. Only extra successful submissions spend the frame budget.
    if (!g_rt_gap_mode || submitted < retired || submitted - retired > (uint64_t)normal) return;
    uint64_t frame = atomic_load_explicit(&g_cur_frame, memory_order_relaxed);
    if (!rt_gap_active(frame)) return;
    if (g_rt_gap_frame != frame) {
        g_rt_gap_frame = frame;
        g_rt_gap_used = 0;
    }
    if (g_rt_gap_used >= RT_GAP_LIMIT) {
        atomic_fetch_add_explicit(&g_rt_gap_capped, 1, memory_order_relaxed);
        return;
    }
    if (mid_cut(normal ? RT_IDLE_DRAWS : RT_GAP_DRAWS) && chunk_submit(0)) {
        ++g_rt_gap_used;
        if (normal) atomic_fetch_add_explicit(&g_rt_gap_one, 1, memory_order_relaxed);
        else atomic_fetch_add_explicit(&g_rt_gap_empty, 1, memory_order_relaxed);
    }
}

static void rt_early_stat(unsigned long long frame) {
    LOG("[perf] rt_early frame=%llu checks=%llu idle=%llu extra_cuts=%llu (cumulative)",
        frame, (unsigned long long)atomic_load_explicit(&g_rt_early_checks, memory_order_relaxed),
        (unsigned long long)atomic_load_explicit(&g_rt_early_idle, memory_order_relaxed),
        (unsigned long long)atomic_load_explicit(&g_rt_early_cuts, memory_order_relaxed));
    LOG("[perf] rt_gap frame=%llu gap_idle_cuts=%llu gap_ahead_cuts=%llu gap_capped=%llu (cumulative)",
        frame, (unsigned long long)atomic_load_explicit(&g_rt_gap_empty, memory_order_relaxed),
        (unsigned long long)atomic_load_explicit(&g_rt_gap_one, memory_order_relaxed),
        (unsigned long long)atomic_load_explicit(&g_rt_gap_capped, memory_order_relaxed));
}
