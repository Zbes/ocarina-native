// Compile with run_aprestore.sh. No Vulkan driver or game data required.
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VK_SUCCESS 0
#define VK_NULL_HANDLE 0
typedef int VkResult, VkPrimitiveTopology, VkPipeline;
typedef struct { char key[17]; } shader;
typedef struct { shader *sh[4]; int tf, id; } pipe_key;
typedef struct {
    VkPipeline p; int pl, alpha, lbpc;
    uint64_t heavy, last, seq;
    int ev, met; void *apw;
} pipe_t;
static pthread_mutex_t g_apq_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_apw_cv = PTHREAD_COND_INITIALIZER;
static _Atomic uint64_t g_presents = 70, g_apn_wait_ns, g_apn_waits;
static _Atomic uint64_t g_restore_queued, g_restore_sync, g_restore_waits, g_restore_ns;
static uint64_t g_ph_back[2], g_apn_queued, g_apq_built, g_apq_failed;
static int g_pg_need = 1, active = 1, capacity = 2, layouts, fail_layout, fail_build;
static int records, met, cached, resets, failures;
enum { PC_EVERY = 64, LM_LONG_NS = 250000000 };
static uint64_t t_lm_ns;
static uint64_t clock_gettime_nsec_np(clockid_t c) {
    struct timespec ts; clock_gettime(c, &ts);
    return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
static void bf_reset(void) { resets++; }
static void vk_start_pipe_failed(const char *a, const char *b) { (void)a; (void)b; failures++; }
static void pk_record(const pipe_key *k) { assert(k->id > 0); records++; }
static void pcache_made_n(int n) { cached += n; }
static void pk_met(const pipe_key *k, pipe_t *pp) { assert(k->id == pp->p); met++; pp->met = 1; }
#include "handoff.inc"

static int apn_on(void) { return active; }
static void pipe_prep(const pipe_key *k) { assert(k->id > 0); }
static VkResult pipe_make_(const pipe_key *k, pipe_t *pp, int only,
                           uint32_t *ns, uint32_t *na, VkPrimitiveTopology *tp) {
    *ns = *na = 1; *tp = 0;
    if (only && fail_layout) return -1;
    if (!pp->pl) { pp->pl = k->id + 16; layouts++; }
    pp->alpha = 1; pp->lbpc = 7;
    if (!only) { if (fail_build) return -1; pp->p = k->id; }
    return VK_SUCCESS;
}
static VkResult pipe_make(const pipe_key *k, pipe_t *pp, uint32_t *ns,
                          uint32_t *na, VkPrimitiveTopology *tp) {
    return pipe_make_(k, pp, 0, ns, na, tp);
}
static int apipe_queue_w(const pipe_key *k, pipe_t *pp, void *kern, apw_t *w) {
    assert(!kern && w->need && pp->apw == w && !pp->p);
    assert(w->res.pl == k->id + 16 && w->res.alpha && w->res.lbpc == 7);
    return capacity > 0 && --capacity >= 0;
}
#include "../gfx_vk_aprestore.inc"

static void finish(pipe_key *k, pipe_t *pp, int success) {
    apw_t *w = pp->apw;
    pthread_mutex_lock(&g_apq_mu);
    w->done = 1; w->pr = success ? VK_SUCCESS : -1;
    if (success) { w->res.p = k->id; apw_rec_add(k, 1, w->restore ? pp : NULL); }
    pthread_cond_broadcast(&g_apw_cv);
    pthread_mutex_unlock(&g_apq_mu);
}
static void *record(void *arg) {
    VkPipeline p = apw_rec_wait(arg);
    assert(p == 11);
    return NULL;
}
static void sync_path(pipe_key k, pipe_t pp) {
    int before = layouts, saved = cached;
    assert(apn_restore(&k, &pp) == &pp && !pp.ev && !pp.apw);
    assert(pp.p == k.id && pp.pl == k.id + 16 && pp.last == 70);
    assert(layouts == before + 1);
    assert(cached == saved + (t_lm_ns >= LM_LONG_NS ? PC_EVERY : 1));
}
int main(int argc, char **argv) {
    (void)argv;
    pipe_key k = {.id=11}, l = {.id=12};
    pipe_t a = {.ev=1}, b = {.ev=1};
    if (argc > 1) {
        sync_path(k, a);
        assert(!g_apn_queued && g_restore_sync == 1 && !g_restore_queued);
        puts("PASS: restore switch keeps the synchronous path");
        return 0;
    }
    assert(apn_restore(&k, &a) == &a && a.apw && !a.p && !a.ev);
    assert(apn_restore(&l, &b) == &b && b.apw && !b.p && !b.ev);
    assert(g_restore_queued == 2 && g_ph_back[0] == 2);
    a.seq = 44; b.seq = 45;
    apw_t *wa = a.apw, *wb = b.apw;
    atomic_fetch_add(&wa->refs, 1); atomic_fetch_add(&wb->refs, 1);
    pthread_t t;
    assert(!pthread_create(&t, NULL, record, wa));
    assert(!apw_take(&k, &a));
    finish(&l, &b, 1);
    assert(apw_take(&l, &b) && b.p == 12 && b.seq == 45);
    pk_met(&l, &b);
    finish(&k, &a, 1);
    apw_rec_drain();   // first entry taken on a later draw, second only at present
    assert(apw_rec_wait(wb) == 12);
    assert(!pthread_join(t, NULL));
    assert(a.seq == 44 && a.p == 11 && a.met && !a.apw && !b.apw);
    assert(cached == 2 && met == 2 && records == 2 && resets == 2 && g_apq_built == 2);
    sync_path(k, (pipe_t){.ev=1});   // queue full, layout reused
    capacity = 2;
    t_lm_ns = LM_LONG_NS;
    sync_path(k, (pipe_t){.ev=1,.heavy=1});
    t_lm_ns = 0;
    sync_path(k, (pipe_t){.ev=1,.met=1});
    k.tf=1; sync_path(k, (pipe_t){.ev=1}); k.tf=0;
    g_pg_need=0; sync_path(k, (pipe_t){.ev=1}); g_pg_need=1;
    active=0; sync_path(k, (pipe_t){.ev=1}); active=1;
    fail_layout=1; sync_path(k, (pipe_t){.ev=1}); fail_layout=0;
    assert(capacity == 2 && g_restore_sync == 7 && g_apn_queued == 2);
    pipe_t c = {.ev=1};
    assert(apn_restore(&k, &c) == &c && c.apw);
    finish(&k, &c, 0); assert(apw_take(&k, &c) && !c.p && !c.apw);
    assert(g_apq_failed == 1 && failures == 1);
    pipe_t e = {.ev=1,.heavy=1};
    int saved = cached;
    fail_build=1; assert(!apn_restore(&l, &e) && !e.p && !e.apw && cached == saved);
    puts("PASS: overlapping pipeline restores, exact binds, adoption, fallback, failed builds");
    return 0;
}
