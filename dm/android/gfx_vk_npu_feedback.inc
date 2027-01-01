// Private, advisory data only. The replay and watchdog never do storage I/O.
// Keep the chosen profile immutable until restart: a different row count needs
// a new HTP graph, and must not evict work while a frame is waiting for it.
#include "npu_balance.h"
static npu_profile g_npu_boot_profile;
static pthread_mutex_t g_npu_report_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_npu_report_cv = PTHREAD_COND_INITIALIZER;
static int g_npu_dirty, g_npu_report;
static uint64_t g_npu_report_count;
static npu_profile g_npu_save;
static _Atomic int g_npu_unavailable;
static _Atomic unsigned g_npu_success_epoch;
static _Atomic int g_npu_last_failed;

static void npu_profile_read(void) {   // NPU thread, before publishing worker_ready
    char path[768]; snprintf(path, sizeof path, "%s/rows-v1.txt", g_npu_dir);
    FILE *f = fopen(path, "r"); if (!f) return;
    unsigned dev, driver; npu_profile p = {0};
    if (fscanf(f, "%u %u %16[0-9a-f] %u %u", &dev, &driver, p.key, &p.total, &p.rows) == 5 &&
        dev == g_vk.props.deviceID && driver == g_vk.props.driverVersion &&
        strlen(p.key) == 16 && npu_balance_valid(p.total, p.rows)) {
        g_npu_boot_profile = p;
        LOG("[npu] balance loaded rows=%u total=%u", p.rows, p.total);
    }
    fclose(f);
}
static int npu_write_private(const char *path, const char *line) {
    char temp[800]; snprintf(temp, sizeof temp, "%s.%d.tmp", path, (int)getpid());
    FILE *f = fopen(temp, "w"); if (!f) return 0;
    int ok = fputs(line, f) >= 0;
    if (fclose(f) == 0 && ok && !rename(temp, path)) return 1;
    unlink(temp); return 0;
}
static void *npu_report_worker(void *unused) {
    (void)unused; pthread_setname_np(pthread_self(), "dm_npu_info");
    const char *dm_android_int_dir(void); const char *dir = dm_android_int_dir();
    if (!dir || !*dir) return NULL;
    const char *const names[] = {"off","waiting","active","failed","watchdog","fallback"};
    for (;;) {
        pthread_mutex_lock(&g_npu_report_mu);
        while (!g_npu_dirty && !g_npu_save.rows) pthread_cond_wait(&g_npu_report_cv, &g_npu_report_mu);
        int dirty = g_npu_dirty, status = g_npu_report; uint64_t count = g_npu_report_count;
        npu_profile p = g_npu_save;
        g_npu_dirty = 0; g_npu_save.rows = 0;
        pthread_mutex_unlock(&g_npu_report_mu);
        char path[768], line[160];
        if (dirty) {
            snprintf(path, sizeof path, "%s/npu-status.txt", dir);
            snprintf(line, sizeof line, "pid=%d\nstatus=%s\nsuccess=%llu\n", (int)getpid(), names[status], (unsigned long long)count);
            if (!npu_write_private(path, line)) LOG("[RED] [npu] status could not be saved");
        }
        if (p.rows) {
            snprintf(path, sizeof path, "%s/rows-v1.txt", g_npu_dir);
            snprintf(line, sizeof line, "%u %u %s %u %u\n", g_vk.props.deviceID, g_vk.props.driverVersion, p.key, p.total, p.rows);
            LOG("[npu] balance next_rows=%u total=%u saved=%d", p.rows, p.total, npu_write_private(path, line));
        }
    }
    return NULL;
}
static void npu_report_start(void) {
    pthread_t t;
    if (!pthread_create(&t, NULL, npu_report_worker, NULL)) pthread_detach(t);
    else LOG("[RED] [npu] status reporting unavailable");
}
static void npu_report_send(int state, uint64_t count) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, npu_report_start);
    pthread_mutex_lock(&g_npu_report_mu);
    g_npu_report = state; g_npu_report_count = count; g_npu_dirty = 1;
    pthread_cond_signal(&g_npu_report_cv);
    pthread_mutex_unlock(&g_npu_report_mu);
}

// Called by the replay. No file polling, and a paused menu retains the last
// outcome. A new activation must complete a new job, including after an off/on.
static void npu_status_present(int mode, int base_missing) {
    static int last = -1;
    static unsigned epoch;
    static uint64_t progress, seen, reported;
    if (mode < 0 || mode == NPU_GPU) return;
    if (mode == NPU_OFF && last == NPU_STAT_OFF) return;
    unsigned generation = atomic_load(&g_npu_epoch);
    if (generation != epoch) {
        epoch = generation; last = -1; progress = g_game_up_dispatches;
    }
    uint64_t success = atomic_load(&g_npu_success);
    if (success != seen || atomic_load(&g_npu_building)) { seen = success; progress = g_game_up_dispatches; }
    int active = success && atomic_load(&g_npu_success_epoch) == epoch;
    int state = npu_report_state(mode == NPU_NPU, atomic_load(&g_npu_gave_up),
        atomic_load(&g_npu_unavailable) || atomic_load(&g_npu_last_failed),
        base_missing || g_game_up_dispatches - progress >= 30, atomic_load(&g_npu_building), active);
    if (state == last && (state != NPU_STAT_ACTIVE || success - reported < 150)) return;
    if (last == -1 && mode == NPU_OFF && !getenv("DM_VK_NPU")) return;
    last = state; reported = success;
    npu_report_send(state, success);
}

// Timestamp one split in 16: before the in-part, after it, after the
// GPU's rows, after the event wait, after the out-part, so in_us and
// out_us sit beside gpu_us/wait_us in the log. Read only on reuse of a
// completed ring slot, with no WAIT flag, no extra queue submission
// and no new GPU dependency. The split decision reads gpu/wait/htp
// exactly as before; in/out are diagnostics. A sample is refused on
// the decision's own span alone (after the in-part to after the wait,
// t[1]..t[3], the three timestamps the split always had): an odd
// in/out stamp or a long in/out part must not refuse a sample the
// decision would have taken, so those only drop in_us/out_us.
static VkQueryPool g_npu_timing;
static void npu_sample_init(void) {
    if (!g_tsq || !(g_vk.props.limits.timestampPeriod > 0)) return;
    VkQueryPoolCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP,
                                .queryCount = 5 * NPU_RING};
    if (vkCreateQueryPool(g_vk.dev, &ci, NULL, &g_npu_timing) != VK_SUCCESS) g_npu_timing = VK_NULL_HANDLE;
}
static void npu_sample_finish(npu_slot *sl) {
    if (!sl->sampled) return;
    sl->sampled = 0;
    uint64_t t[5];
    uint32_t htp = atomic_load(&sl->htp_us);
    if (!htp || vkGetQueryPoolResults(g_vk.dev, g_npu_timing, (uint32_t)(sl - g_npu_slot) * 5, 5,
            sizeof t, t, sizeof t[0], VK_QUERY_RESULT_64_BIT) != VK_SUCCESS ||
        t[2] <= t[1] || t[3] < t[2]) return;
    double us = g_vk.props.limits.timestampPeriod * 0.001;
    if ((double)(t[3] - t[1]) * us > 20000) return;
    // in/out past the balance's own cap are left out of its sums
    // (npu_balance.h), as a stamp out of order is here.
    double in_d = t[1] >= t[0] ? (double)(t[1]-t[0]) * us : -1;
    double out_d = t[4] >= t[3] ? (double)(t[4]-t[3]) * us : -1;
    uint32_t in_us = in_d >= 0 && in_d <= 10000 ? (uint32_t)(in_d + 0.5) : UINT32_MAX;
    uint32_t out_us = out_d >= 0 && out_d <= 10000 ? (uint32_t)(out_d + 0.5) : UINT32_MAX;
    static npu_balance b; static npu_profile shape;
    static uint32_t candidate; static int saved;
    if (sl->profile.total != shape.total || sl->profile.rows != shape.rows || strcmp(shape.key, sl->profile.key)) {
        shape = sl->profile; b = (npu_balance){0}; candidate = 0;
    }
    if (!npu_balance_sample(&b, (uint32_t)((t[2]-t[1])*us + 0.5), (uint32_t)((t[3]-t[2])*us + 0.5), htp,
                            in_us, out_us)) return;
    uint32_t next = npu_balance_next(&b, shape.total, shape.rows);
    LOG("[perf] npu_split samples=%u npu_rows=%u gpu_rows=%u gpu_us=%u wait_us=%u htp_us=%u proposed=%u in_us=%u out_us=%u",
        b.count, shape.rows, shape.total - shape.rows, b.gpu_us/b.count, b.wait_us/b.count, b.inference_us/b.count, next,
        b.in_us/b.count, b.out_us/b.count);
    // Two independent windows must agree. Only the following run reads the new
    // split, and only with the same device, driver, network and workgroup count.
    if (!saved && candidate == next && next != shape.rows && !getenv("DM_VK_NPU_ROWS")) {
        saved = 1;
        pthread_mutex_lock(&g_npu_report_mu);
        g_npu_save = shape; g_npu_save.rows = next;
        pthread_cond_signal(&g_npu_report_cv);
        pthread_mutex_unlock(&g_npu_report_mu);
    }
    candidate = next; b = (npu_balance){0};
}
