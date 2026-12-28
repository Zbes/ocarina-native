// The replay owns the layout; queue [1] fills in the pipeline. On a full
// queue pipe_make reuses the layout here. No draw goes to the optional queue.
static int apn_submit(const pipe_key *k, pipe_t *pp, int restore) {
    apw_t *w = calloc(1, sizeof *w);
    if (!w) return 0;
    uint32_t ns, nva; VkPrimitiveTopology tp;
    pipe_prep(k);
    if (pipe_make_(k, pp, 1, &ns, &nva, &tp) != VK_SUCCESS) {
        pp->pl = VK_NULL_HANDLE; free(w); return 0;
    }
    w->need = 1; w->restore = restore; atomic_store(&w->refs, 1);
    w->res.pl = pp->pl; w->res.alpha = pp->alpha; w->res.lbpc = pp->lbpc;
    pp->apw = w;
    if (apipe_queue_w(k, pp, NULL, w)) { g_apn_queued++; return 1; }
    pp->apw = NULL; free(w); return 0;
}

// A warmed graphics entry outside the retained set was destroyed before
// binding. Restoring a group of those one by one serialised their cache
// loads on the replay thread. Build them beside the replay and each other,
// waiting at R_BINDPW. Keep scratch-heavy and special draws synchronous.
static int apn_restore_on(void) {
    static int on = -1;
    if (on < 0) { const char *v = getenv("DM_VK_ASYNC_RESTORE"); on = !(v && *v == '0'); }
    return on;
}
static pipe_t *apn_restore(const pipe_key *k, pipe_t *pp) {
    pp->ev = 0; g_ph_back[0]++;
    if (!pp->heavy && !pp->met && !k->tf && g_pg_need && apn_on() && apn_restore_on() && apn_submit(k, pp, 1)) {
        atomic_fetch_add(&g_restore_queued, 1);
        return pp;
    }
    atomic_fetch_add(&g_restore_sync, 1);
    uint32_t ns, nva; VkPrimitiveTopology tp;
    if (pipe_make(k, pp, &ns, &nva, &tp) != VK_SUCCESS) {
        pp->p = VK_NULL_HANDLE; pp->pl = VK_NULL_HANDLE; return NULL;
    }
    pk_record(k);
    pcache_made_n(t_lm_ns >= LM_LONG_NS ? PC_EVERY : 1);
    pp->last = atomic_load(&g_presents);
    return pp;
}
