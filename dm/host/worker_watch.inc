// Included once by hle_thread.c on Android. This list contains only live
// guest workers. Registration and exit run outside the guest scheduler
// mutex. A presentation never waits for a worker to start or retire.
#include "game_clock.h"
#include "worker_policy.h"

extern int dm_worker_cores_on(void);
extern uint64_t dm_worker_extra_cpus(void);
extern uint64_t dm_worker_affinity(int32_t tid);
extern int dm_worker_set_cpus(int32_t tid, uint64_t mask);
extern int dm_thermal_now(void);
extern float dm_thermal_headroom(void);

typedef struct gw_slot {
    struct gw_slot *next;
    uint64_t id, previous, original;
    int32_t tid;
    clockid_t clock;
} gw_slot;
static __thread gw_slot gw_self;
static pthread_mutex_t gw_lock = PTHREAD_MUTEX_INITIALIZER;
static gw_slot *gw_list, *gw_active;
static uint64_t gw_extra, gw_frame, gw_wall;
static gw_policy gw_choice;
static int gw_enabled, gw_paused, gw_refused;

static void gw_init(int clock_enabled) {
    gw_enabled = clock_enabled;
    // Cache topology even when the switch starts off: the side menu
    // can enable it during play. Only the live switch can grant access.
    gw_extra = gw_enabled ? dm_worker_extra_cpus() : 0;
}

static void gw_register(uint64_t id) {
    if (!gw_enabled || gw_self.id) return;
    clockid_t clk;
    if (pthread_getcpuclockid(pthread_self(), &clk) || clk == CLOCK_THREAD_CPUTIME_ID) return;
    pthread_mutex_lock(&gw_lock);
    gw_self = (gw_slot){.id = id, .tid = gettid(), .clock = clk, .next = gw_list};
    gw_list = &gw_self;
    pthread_mutex_unlock(&gw_lock);
}

// Called with gw_lock held. On a failed restore, retain the live owner
// for a retry and never extend a second thread's set.
static int gw_restore(void) {
    if (!gw_active) return 1;
    if (!dm_worker_set_cpus(gw_active->tid, gw_active->original)) {
        gw_refused = 1;
        return 0;
    }
    gw_active = NULL;
    return 1;
}
static void gw_unregister(void) {
    if (!gw_self.id) return;
    pthread_mutex_lock(&gw_lock);
    if (gw_active == &gw_self) { gw_restore(); gw_active = NULL; }
    if (gw_self.id == gw_choice.last) gw_choice = (gw_policy){0};
    for (gw_slot **p = &gw_list; *p; p = &(*p)->next) {
        if (*p == &gw_self) { *p = gw_self.next; break; }
    }
    gw_self.id = 0;
    pthread_mutex_unlock(&gw_lock);
}

void dm_guest_workers_pause(int on) {
    pthread_mutex_lock(&gw_lock);
    if (on >= 0) gw_paused = on;  // -1 resets on cap or CPU changes without resuming
    gw_frame = gw_wall = 0;
    gw_choice = (gw_policy){0};
    gw_restore();
    pthread_mutex_unlock(&gw_lock);
}

// Roll back immediately if the OS filtered the entire extra cluster.
// Never use the game's thread ID as a Linux tid, even on the first run.
static void gw_apply(gw_slot *w) {
    if (gw_active == w || !gw_restore() || !w || gw_refused) return;
    uint64_t original = dm_worker_affinity(w->tid);
    if (!original || (original & gw_extra)) return;
    if (!dm_worker_set_cpus(w->tid, original | gw_extra)) { gw_refused = 1; return; }
    gw_active = w;
    w->original = original;
    uint64_t m = dm_worker_affinity(w->tid);
    if (!(m & gw_extra) || (m & original) != original) {
        gw_refused = 1;
        gw_restore();
    }
}

void dm_guest_worker_window(const gc_stats *s, uint64_t frame, int cap, double gpu_ms) {
    if (!gw_enabled) return;
    // Thermal probes can call binder. Do not hold any registry lock.
    int probe = gw_extra && dm_worker_cores_on() && cap == 30;
    int thermal = probe ? dm_thermal_now() : -1;
    float heat = probe ? dm_thermal_headroom() : -1;
    if (pthread_mutex_trylock(&gw_lock)) return;
    if (gw_paused) { pthread_mutex_unlock(&gw_lock); return; }
    int requested = dm_worker_cores_on();
    uint64_t now = gc_time_ns(CLOCK_MONOTONIC);
    uint64_t frames = gw_frame && frame > gw_frame ? frame - gw_frame : 0;
    uint64_t wall = gw_wall && now > gw_wall ? now - gw_wall : 0;
    gw_wall = now;
    gw_frame = frame;
    // A skipped window, a clock discontinuity or a pause invalidates
    // every delta. The unlocked pacer's per-frame cpu_seen is untouched.
    if (!wall || wall > UINT64_C(12000000000)) frames = 0;
    const gc_sender *top = &s->senders[s->top];
    gw_cost first = {.id = top->tid, .wake_ns = top->ns, .wakes = top->n};
    gw_cost other = {0}, busy = {0}, candidate = {0};
    gw_cost incumbent = {0}, rank = {0};
    gw_slot *sender = NULL, *selected = NULL, *prior = NULL;
    unsigned count = 0, index = 0, prior_index = 0, stalled = 0;
    for (gw_slot *w = gw_list; w; w = w->next) {
        uint64_t cpu = gc_time_ns(w->clock);
        uint64_t ns = gw_delta(w->previous, cpu, frames, wall);
        w->previous = cpu;
        if (ns) ++count;
        if (ns > busy.cpu_ns) busy = (gw_cost){.id = w->id, .cpu_ns = ns};
        if (w->id == first.id) { sender = w; first.cpu_ns = ns; }
        for (unsigned j = 0; j < GC_SENDERS && s->senders[j].tid; ++j) {
            const gc_sender *v = &s->senders[j];
            if (v->tid != w->id) continue;
            gw_cost cost = {w->id, ns, v->ns, v->n};
            if (w->id != first.id && v->ns > other.wake_ns) other = cost;
            // A relay with long elapsed waits can hide the actual worker.
            // Rank only recurrent senders doing measurable CPU work.
            if (requested && gw_recurrent(s->slow_frames[j], s->slow) &&
                    gw_eligible(cost, GW_FRAMES)) {
                if (gw_stalled(s->slow_frames[j], s->slow_excess[j])) {
                    ++stalled;
                    break;
                }
                gw_cost score = gw_rank(cost, s->slow, s->slow_excess[j]);
                if (w->id == gw_choice.last) {
                    incumbent = cost;
                    prior = w;
                    prior_index = j;
                }
                if (gw_prefer(score, rank, 0)) {
                    rank = score;
                    candidate = cost;
                    selected = w;
                    index = j;
                }
            }
            break;
        }
    }
    // Compare to the actual leader after scanning the complete list so
    // an intermediate challenger cannot displace a close incumbent.
    uint64_t leader = candidate.id;
    int bridge = 0;
    if (prior && prior != selected) {
        gw_cost old = gw_rank(incumbent, s->slow, s->slow_excess[prior_index]);
        int tied = gw_prefer(old, rank, gw_choice.last);
        bridge = !tied && gw_bridge(&gw_choice, old, rank,
                                     s->slow_excess[prior_index], s->slow_excess[index]);
        if (tied || bridge) {
            candidate = incumbent;
            selected = prior;
            index = prior_index;
        }
    }
    unsigned selected_late = selected ? s->slow_frames[index] : 0;
    uint64_t excess = selected ? s->slow_excess[index] : 0;
    uint64_t previous = gw_active ? gw_active->id : 0;
    uint64_t before = sender ? dm_worker_affinity(sender->tid) : 0;
    unsigned late = s->slow_frames[s->top];
    uint64_t chosen = gw_pick(&gw_choice, candidate, requested && gw_extra && !gw_refused && !s->wake_lost,
                              cap, s->n, s->slow, thermal, heat, gpu_ms);
    gw_choice.bridged = bridge && chosen;
    gw_apply(chosen ? selected : NULL);
    uint64_t active = gw_active ? gw_active->id : 0;
    uint64_t after = sender ? dm_worker_affinity(sender->tid) : 0;
    uint64_t active_mask = !gw_active ? 0 :
        gw_active == sender ? after : dm_worker_affinity(gw_active->tid);
    int refused = gw_refused;
    unsigned cooldown = gw_choice.cooldown, pairs = gw_choice.pairs;
    unsigned reference = gw_choice.reference;
    pthread_mutex_unlock(&gw_lock);
    const double ms = 1e-6 / GW_FRAMES;
    LOG("[perf] game_workers frame=%llu cap=%d measured=%u span=%llu busy_tid=%llu busy_cpu_ms=%.3f "
        "wake_tid=%llu wake_cpu_ms=%.3f other_tid=%llu other_cpu_ms=%.3f other_wait_ms=%.3f "
        "mask_before=%llx mask_after=%llx requested=%d extra=%llx active_tid=%llu refused=%d "
        "thermal=%d forecast=%.2f gpu_ms=%.2f cooldown=%u wake_slow_frames=%u "
        "candidate_tid=%llu candidate_cpu_ms=%.3f candidate_late=%u "
        "leader_tid=%llu prev_active_tid=%llu active_mask=%llx bridged=%d candidate_late_ms=%.3f "
        "stalled_senders=%u trial_pairs=%u reference_slow=%u",
        (unsigned long long)frame, cap, count, (unsigned long long)frames,
        (unsigned long long)busy.id, busy.cpu_ns*ms, (unsigned long long)first.id, first.cpu_ns*ms,
        (unsigned long long)other.id, other.cpu_ns*ms, other.wake_ns*ms,
        (unsigned long long)before, (unsigned long long)after, requested, (unsigned long long)gw_extra,
        (unsigned long long)active, refused, thermal, (double)heat, gpu_ms, cooldown, late,
        (unsigned long long)candidate.id, candidate.cpu_ns*ms, selected_late,
        (unsigned long long)leader, (unsigned long long)previous, (unsigned long long)active_mask,
        bridge && chosen, selected_late ? excess * 1e-6 / selected_late : 0.0,
        stalled, pairs, reference);
}
