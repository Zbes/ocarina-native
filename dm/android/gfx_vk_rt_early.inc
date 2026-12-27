// OP_SET_RT only. Leave the usual 48-draw rule and mid-pass cuts alone.
// Try an earlier cut only for a real change that just ended a render pass.
enum { RT_IDLE_DRAWS = 32 };
static int g_rt_early_mode = -1;   // replay thread
static _Atomic uint64_t g_rt_early_checks, g_rt_early_idle, g_rt_early_cuts;

static inline void rt_submit_if_needed(int had_pass, int same_rt) {
    if (same_rt) return;
    if (!C || C->ndraw >= EARLY_DRAWS || C->ndraw < RT_IDLE_DRAWS) {
        if (mid_cut(EARLY_DRAWS)) flush();
        return;
    }
    // Without RT_KEEP the same bindings can also have ended a pass.
    if (!had_pass || !rt_keep_on()) return;
    if (g_rt_early_mode < 0) {
        const char *e = getenv("DM_VK_RT_EARLY");
        g_rt_early_mode = !(e && *e == '0');
        LOG("[perf] DM_VK_RT_EARLY=%d (idle RT change mark %d, normal %d)", g_rt_early_mode, RT_IDLE_DRAWS, EARLY_DRAWS);
    }
    if (!g_rt_early_mode) return;
    atomic_fetch_add_explicit(&g_rt_early_checks, 1, memory_order_relaxed);
    // The replay owns queued. The recorder publishes done AFTER submit_or_fence
    // increments g_q_subs. Acquire it first to cover the handoff between queues.
    if (g_rq_subs_queued != atomic_load_explicit(&g_rq_subs_done, memory_order_acquire)) return;
    uint64_t retired = atomic_load_explicit(&g_q_done, memory_order_relaxed);
    if (atomic_load_explicit(&g_q_subs, memory_order_relaxed) != retired) return;
    atomic_fetch_add_explicit(&g_rt_early_idle, 1, memory_order_relaxed);
    // mid_cut retains vk_safe, MID_AHEAD and MID_CAP. Count actual new chunks.
    if (mid_cut(RT_IDLE_DRAWS) && chunk_submit(0))
        atomic_fetch_add_explicit(&g_rt_early_cuts, 1, memory_order_relaxed);
}

static void rt_early_stat(unsigned long long frame) {
    LOG("[perf] rt_early frame=%llu checks=%llu idle=%llu extra_cuts=%llu (cumulative)",
        frame, (unsigned long long)atomic_load_explicit(&g_rt_early_checks, memory_order_relaxed),
        (unsigned long long)atomic_load_explicit(&g_rt_early_idle, memory_order_relaxed),
        (unsigned long long)atomic_load_explicit(&g_rt_early_cuts, memory_order_relaxed));
}
