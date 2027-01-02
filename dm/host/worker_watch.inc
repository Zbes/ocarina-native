// Included once by hle_thread.c on Android. This list contains only live
// guest workers. Registration and exit run outside the guest scheduler
// mutex. A presentation never waits for a worker to start or retire.
#include "game_clock.h"
#include "worker_policy.h"
#include "present_wait.h"

extern int dm_worker_cores_on(void);
extern uint64_t dm_worker_extra_cpus(void);
extern uint64_t dm_worker_affinity(int32_t tid);
extern int dm_worker_set_cpus(int32_t tid, uint64_t mask);
extern int dm_thermal_now(void);
extern float dm_thermal_headroom(void);

static gc_source g_guest_clock;
typedef struct gw_slot {
    struct gw_slot *next;
    uint64_t id, previous, step_cpu, original;
    int32_t tid;
    clockid_t clock;
    _Atomic uint64_t evidence;
    _Atomic uint64_t tail_tag, tail_wall, tail_cpu;
} gw_slot;
static __thread gw_slot gw_self;
static __thread pw_history gw_blocks;
static __thread uint64_t gw_native_begin;
static pthread_mutex_t gw_lock = PTHREAD_MUTEX_INITIALIZER;
static gw_slot *gw_list, *gw_active;
static uint64_t gw_extra, gw_frame, gw_wall;
static gw_policy gw_choice;
static int gw_enabled, gw_paused, gw_refused;
static uint64_t gw_step_frame, gw_step_wall;
static gc_stats gw_base;
static unsigned gw_trials, gw_reverts, gw_checks, gw_working;
static _Atomic int gw_probing;
// The main guest is not in gw_list. It sometimes produces the next
// frame while the presenting guest sits in a single long address wait.
// There are no worker windows until that frame arrives. Publish only
// a timestamp and CPU clock sample, never another thread's TLS.
static gw_slot gw_primary;
static _Atomic uint64_t gw_pending, gw_pending_cpu, gw_help_tag, gw_help_at, gw_help_end;
static _Atomic int gw_help_on;
static int gw_help_permit;
static uint64_t gw_probe_tag, gw_check_at, gw_check_cpu, gw_next_help;
static _Atomic uint64_t gw_sampled_wait;
// A long wait may have no known sender until it finishes. Publish only
// the guest ID and elapsed interval of a temporary affinity trial to G.
static _Atomic uint64_t gw_trial_tag, gw_trial_id, gw_trial_at, gw_trial_end;
static _Atomic int gw_trial_on;
static uint64_t gw_trial_parent, gw_trial_checked;

// Observe the main guest's existing wait publication. A racing change
// simply drops the sample. No scheduler lock on the Android event loop.
static inline uint64_t gw_main_address(void) {
    const gc_source *s = &g_guest_clock;
    unsigned seq = s->seq;
    if ((seq & 1) || s->kind != PW_ADDRESS || !s->live || s->signal_at) return 0;
    uint64_t start = s->start;
    return s->seq == seq ? start : 0;
}

// The sender of a new address may be unknown until it wakes the main
// guest. Take one baseline per live worker only once a wait has already
// missed a frame. The guest that signals reads its own baseline under G.
// Slot lifetime and the single writer are protected by gw_lock. No
// partial interval contributes to the steady-state policy or frame pacing.
static void gw_sample_tail(uint64_t start) {
    if (gw_paused || gw_sampled_wait == start || gw_main_address() != start) return;
    gw_sampled_wait = start;
    for (gw_slot *w = gw_list; w; w = w->next) {
        if (g_guest_clock.start != start || g_guest_clock.signal_at) break;
        uint64_t wall = gc_time_ns(CLOCK_MONOTONIC), cpu = gc_time_ns(w->clock);
        if (!cpu || wall <= start) continue;
        atomic_store_explicit(&w->tail_wall,wall,memory_order_relaxed);
        atomic_store_explicit(&w->tail_cpu,cpu,memory_order_relaxed);
        atomic_store_explicit(&w->tail_tag,start,memory_order_release);
    }
}

// Called under G. Only follow a presenter recently signalled by the main
// guest. A timeout, cancellation or signal from any other source disarms it.
static inline void gw_watch_producer(pw_point p, uint64_t last) {
    if (!last || !p.cpu || p.wall <= last || p.wall-last > UINT64_C(2000000000) ||
        !atomic_load_explicit(&gw_probing,memory_order_relaxed) || gw_pending) return;
    gw_pending_cpu = p.cpu;
    gw_pending = p.wall;
}
static inline uint64_t gw_finish_producer(uint64_t start, uint64_t at) {
    if (!start || gw_pending != start) return 0;
    gw_pending = 0;
    if (gw_help_tag != start) return 0;
    uint64_t begin = gw_help_at, end = gw_help_end;
    if (end && end < at) at = end;
    return at > begin ? at-begin : 0;
}
typedef struct {
    unsigned invalid, heat, gpu, quiet, cooling, off;
    unsigned late, cpu, coverage, overlap, stall, selected, regress, bursts;
    uint64_t work_us, last;
} gw_reasons;
static gw_reasons gw_reason;

// One atomic update per measured signal. Separate counters could charge
// a check and its CPU evidence to different decisions. At most 1200
// non-overlapping waits >2 ms fit in a valid 2.4 s step.
static inline uint64_t gw_evidence(unsigned checked, unsigned active, unsigned us) {
    return checked | ((uint64_t)active << 12) | ((uint64_t)us << 36);
}
static inline uint64_t gw_burst_bit(void) { return UINT64_C(1)<<24; }

// Only the main guest's address waits enter these two functions, with
// the existing scheduler lock held. Keep no thread pointers. A task that
// exits or a recycled Linux tid cannot earn credit for another guest.
// Keep two addresses per bucket. A new address can borrow one recent
// sender. A sample must match the actual guest, clock and wait start.
typedef struct { uint64_t id, cpu; clockid_t clock; } gw_probe;
typedef struct { uint64_t addr; gw_probe recent[2]; } gw_address;
static gw_address gw_addresses[16][2];
static gw_probe gw_latest;
static struct { uint64_t addr, start; gw_probe p[2]; } gw_wait;
static inline gw_address *gw_address_for(uint64_t addr) {
    return gw_addresses[((addr >> 2) ^ (addr >> 8)) & 15];
}
static inline void gw_probe_wait(uint64_t addr, uint64_t start) {
    if (!atomic_load_explicit(&gw_probing, memory_order_relaxed)) return;
    gw_address *a = gw_address_for(addr);
    if (a[0].addr != addr) ++a;
    gw_wait.addr = addr;
    gw_wait.start = start;
    gw_wait.p[0] = a->addr == addr ? a->recent[0] : gw_latest;
    gw_wait.p[1] = a->addr == addr ? a->recent[1] : (gw_probe){0};
    for (unsigned i = 0; i < 2 && gw_wait.p[i].id; ++i)
        gw_wait.p[i].cpu = gc_time_ns(gw_wait.p[i].clock);
}
static inline pw_chain gw_probe_signal(uint64_t addr, uint64_t start, uint64_t at, uint64_t id) {
    if (!id || id != gw_self.id || !gc_excess(start, at)) return (pw_chain){0};
    pw_chain trace = pw_trace(&gw_blocks,start,at,0);
    int probing = atomic_load_explicit(&gw_probing, memory_order_relaxed);
    gw_probe p = gw_wait.p[gw_wait.p[0].id == id ? 0 : 1];
    if (probing && gw_wait.start == start && gw_wait.addr == addr && p.id == id &&
        p.clock == gw_self.clock && p.cpu) {
        uint64_t cpu = gc_time_ns(p.clock);
        if (cpu && cpu >= p.cpu && cpu-p.cpu <= at-start+100000) {
            trace.cpu_plus_one = cpu-p.cpu+1;
            unsigned active = trace.blocked <= (at-start)/2 && gw_overlap(at-start, p.cpu, cpu);
            unsigned us = active ? (unsigned)((cpu-p.cpu)/1000) : 0;
            uint64_t evidence = gw_evidence(1,active,us);
            if (active && gw_strong(at-start,cpu-p.cpu,trace.blocked)) evidence |= gw_burst_bit();
            atomic_fetch_add_explicit(&gw_self.evidence, evidence, memory_order_relaxed);
        }
    }
    if (!trace.cpu_plus_one && trace.span >= 40000000 &&
        atomic_load_explicit(&gw_self.tail_tag,memory_order_acquire) == start) {
        uint64_t from = atomic_load_explicit(&gw_self.tail_wall,memory_order_relaxed);
        uint64_t base = atomic_load_explicit(&gw_self.tail_cpu,memory_order_relaxed);
        uint64_t cpu = gc_time_ns(gw_self.clock);
        if (from > start && at > from && base && cpu >= base && cpu-base <= at-from+100000) {
            trace.tail_ns = at-from;
            trace.tail_cpu_plus_one = cpu-base+1;
        }
    }
    if (trace.span >= 40000000 && gw_trial_tag == start) {
        uint64_t from = gw_trial_at, end = gw_trial_end, trial = gw_trial_id;
        if (end && end < at) at = end;
        if (gw_trial_tag == start && from > start && at > from) {
            trace.trial_tid = trial;
            trace.trial_ns = at-from;
        }
    }
    if (!probing) return trace;
    gw_address *a = gw_address_for(addr);
    if (a[0].addr != addr) {
        gw_address old = a[1];
        a[1] = a[0];
        a[0] = old.addr == addr ? old : (gw_address){.addr=addr};
    }
    if (a->recent[0].id != id) a->recent[1] = a->recent[0];
    gw_latest = a->recent[0] = (gw_probe){.id=id, .clock=gw_self.clock};
    return trace;
}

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
    gw_blocks = (pw_history){0};
    gw_native_begin = 0;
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
    if (gw_active == &gw_primary) {
        gw_help_end = gc_time_ns(CLOCK_MONOTONIC);
        gw_help_on = 0;
    } else if (gw_trial_on) {
        gw_trial_end = gc_time_ns(CLOCK_MONOTONIC);
        gw_trial_on = 0;
    }
    gw_active = NULL;
    return 1;
}
static void gw_primary_set(uint64_t id, int32_t tid, clockid_t clk) {
    pthread_mutex_lock(&gw_lock);
    if (gw_trial_on) gw_restore();
    if (gw_active == &gw_primary) { gw_restore(); gw_active = NULL; }
    gw_primary = (gw_slot){.id=id, .tid=tid, .clock=clk};
    gw_pending = 0;
    gw_help_on = gw_help_permit = 0;
    pthread_mutex_unlock(&gw_lock);
}
static void gw_unregister(void) {
    if (!gw_self.id) return;
    pthread_mutex_lock(&gw_lock);
    if (gw_active == &gw_self) {
        gw_restore();
        gw_trial_on = 0;
        gw_active = NULL;
    }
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
    // Never bridge a pause with an in-flight partial sample.
    if (gw_sampled_wait)
        for (gw_slot *w=gw_list; w; w=w->next) w->tail_tag=0;
    gw_frame = gw_wall = gw_step_frame = gw_step_wall = 0;
    gw_base = (gc_stats){0};
    gw_checks = gw_working = gw_trials = gw_reverts = 0;
    gw_reason = (gw_reasons){0};
    gw_pending = 0;
    gw_help_permit = 0;
    atomic_store_explicit(&gw_probing, 0, memory_order_relaxed);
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

// The presenter and main guest must both still be waiting. No worker
// can be identified with certainty before the signal. Take at most one
// additional sweep after 24 ms of measured work. Reject ambiguous or
// stale samples instead of preferring the last sender by ID.
static void gw_try_secondary(uint64_t wait, uint64_t parent, uint64_t now) {
    if (wait != gw_sampled_wait || now < wait+64000000 || now > wait+140000000 ||
        wait == gw_trial_checked || now < gw_next_help || gw_active) return;
    gw_slot *best = NULL;
    uint64_t best_cpu = 0;
    for (gw_slot *w = gw_list; w; w = w->next) {
        if (w->tail_tag != wait) continue;
        uint64_t from = w->tail_wall, base = w->tail_cpu;
        if (now < from+24000000) return;
        uint64_t cpu = gc_time_ns(w->clock);
        if (!cpu || cpu < base || cpu-base > now-from+1000000) continue;
        uint64_t work = cpu-base, span = now-from;
        if (work < span/2) continue;
        if (best || work < span*4/5) { best = NULL; break; }
        best = w;
        best_cpu = cpu;
    }
    gw_trial_checked = wait;
    if (!best || parent != gw_pending || gw_main_address() != wait) return;
    gw_apply(best);
    if (gw_active != best) return;
    gw_trial_tag = 0;
    gw_check_at = gw_trial_at = gc_time_ns(CLOCK_MONOTONIC);
    gw_check_cpu = best_cpu;
    gw_trial_parent = parent;
    gw_trial_id = best->id;
    gw_trial_end = 0;
    gw_trial_on = 1;
    gw_trial_tag = wait;
    gw_next_help = now + UINT64_C(2000000000);
    if (parent != gw_pending || gw_main_address() != wait || gw_refused) gw_restore();
}

// Called by the existing Android foreground loop. Never wake a thread
// for this test, and never take the scheduler lock or wait on gw_lock.
// Reuse a recent cool, GPU-safe window and the single extra-core slot.
void dm_guest_producer_tick(void) {
    uint64_t tag = gw_pending;
    int on = gw_help_on || gw_trial_on;
    uint64_t wait = gw_main_address();
    int sample = wait && wait != gw_sampled_wait;
    if (!tag && !on && !sample) return;
    uint64_t now = gc_time_ns(CLOCK_MONOTONIC);
    sample = sample && now > wait && now-wait >= 40000000;
    int secondary = tag && wait && wait != gw_trial_checked && now >= wait+64000000 &&
        now <= wait+140000000;
    int check = on || secondary || (tag && now > tag && now-tag >= 40000000 && now-tag <= 100000000);
    if (!sample && !check) return;
    if (pthread_mutex_trylock(&gw_lock)) return;
    if (sample) gw_sample_tail(wait);
    if (!check) { pthread_mutex_unlock(&gw_lock); return; }
    int safe = tag && tag == gw_pending && gw_primary.id && gw_help_permit &&
        !gw_paused && !gw_refused && !gw_choice.cooldown && dm_worker_cores_on() &&
        gw_step_wall && now >= gw_step_wall && now-gw_step_wall <= UINT64_C(2400000000);
    if (gw_active == &gw_primary || gw_trial_on) {
        // Both trials use the single existing allowance. Revoke as soon
        // as the wait ends, the worker blocks or a safety gate changes.
        int live = gw_trial_on ?
            tag == gw_trial_parent && wait && gw_trial_tag == wait &&
                now-wait < 480000000 && gw_main_address() == wait :
            tag == gw_help_tag && now-tag < 480000000 && !gw_main_address();
        if (!safe || !live) gw_restore();
        else if (now >= gw_check_at + 24000000) {
            uint64_t cpu = gc_time_ns(gw_active->clock);
            if (cpu <= gw_check_cpu || cpu-gw_check_cpu < (now-gw_check_at)/2) gw_restore();
            gw_check_at = now;
            gw_check_cpu = cpu;
        }
    } else if (safe && secondary) {
        gw_try_secondary(wait,tag,now);
    } else if (safe && !on && !gw_active && tag != gw_probe_tag && now >= gw_next_help &&
               !gw_main_address()) {
        gw_probe_tag = tag;
        uint64_t from = gw_pending_cpu, cpu = gc_time_ns(gw_primary.clock);
        uint64_t span = now-tag;
        if (cpu > from && cpu-from >= span*2/3 && cpu-from <= span+100000 && tag == gw_pending) {
            gw_apply(&gw_primary);
            if (gw_active == &gw_primary) {
                gw_help_on = 1;
                gw_next_help = now + UINT64_C(2000000000);
                gw_check_at = gw_help_at = gc_time_ns(CLOCK_MONOTONIC);
                gw_check_cpu = cpu;
                gw_help_end = 0;
                gw_help_tag = tag;
                if (tag != gw_pending || gw_refused) gw_restore();
            }
        }
    }
    pthread_mutex_unlock(&gw_lock);
}

// The presenter grows a single sender table in insertion order for 150
// frames. Read a 30-frame delta without changing its diagnostic totals.
static int gw_slice(const gc_stats *s, gc_stats *out) {
    unsigned span = s->n + s->missed;
    if (span == GW_STEP) gw_base = (gc_stats){0};
    int valid = span == gw_base.n + gw_base.missed + GW_STEP &&
        s->n >= gw_base.n && s->missed >= gw_base.missed &&
        s->slow >= gw_base.slow && s->wake_lost == gw_base.wake_lost;
    out->n = s->n - gw_base.n;
    out->slow = s->slow - gw_base.slow;
    for (unsigned j = 0; j < GC_SENDERS; ++j) {
        gc_sender a = gw_base.senders[j], b = s->senders[j];
        if ((a.tid && a.tid != b.tid) || b.n < a.n || b.ns < a.ns ||
            s->slow_frames[j] < gw_base.slow_frames[j] ||
            s->slow_excess[j] < gw_base.slow_excess[j]) valid = 0;
        if (!b.tid) break;
        out->senders[j] = (gc_sender){b.tid,b.ns-a.ns,b.n-a.n};
        out->slow_frames[j] = s->slow_frames[j] - gw_base.slow_frames[j];
        out->slow_excess[j] = s->slow_excess[j] - gw_base.slow_excess[j];
    }
    gw_base = *s;
    return valid;
}

void dm_guest_worker_window(const gc_stats *totals, uint64_t frame, int cap, double gpu_ms) {
    if (!gw_enabled) return;
    // Thermal probes can call binder. Do not hold any registry lock.
    // DM_WORKER_EXTRA_40=0 keeps the trial at the 30 cap only, as
    // before 1.9.14; the fast-cores switch stays the master gate.
    static int extra_40 = -1;
    if (extra_40 < 0) { const char *e = getenv("DM_WORKER_EXTRA_40"); extra_40 = !e || atoi(e) != 0; }
    int probe = gw_extra && dm_worker_cores_on() && gw_cap_allowed(cap) &&
                (cap == 30 || extra_40);
    int thermal = probe ? dm_thermal_now() : -1;
    float heat = probe ? dm_thermal_headroom() : -1;
    if (pthread_mutex_trylock(&gw_lock)) return;
    if (gw_paused) { pthread_mutex_unlock(&gw_lock); return; }
    int requested = dm_worker_cores_on();
    uint64_t now = gc_time_ns(CLOCK_MONOTONIC);
    int report = totals->n + totals->missed == GW_FRAMES;
    gc_stats step = {0};
    int valid = gw_slice(totals, &step);
    const gc_stats *s = &step;
    uint64_t span = gw_step_frame && frame > gw_step_frame ? frame - gw_step_frame : 0;
    uint64_t dt = gw_step_wall && now > gw_step_wall ? now - gw_step_wall : 0;
    gw_step_frame = frame;
    gw_step_wall = now;
    valid = valid && span == GW_STEP && dt && dt <= UINT64_C(2400000000);
    // A GPU-bound interval must revoke affinity, but it must not blind
    // CPU sampling in the *following* interval when the GPU recovers.
    int observe = requested && probe && !gw_refused && gw_cool(thermal,heat);
    int permit = observe && gw_safe(thermal,heat,gpu_ms);
    unsigned passed = 0;
    uint64_t frames = gw_frame && frame > gw_frame ? frame - gw_frame : 0;
    uint64_t wall = gw_wall && now > gw_wall ? now - gw_wall : 0;
    if (report) { gw_wall = now; gw_frame = frame; }
    // A skipped window, a clock discontinuity or a pause invalidates
    // every delta. The unlocked pacer's per-frame cpu_seen is untouched.
    if (!wall || wall > UINT64_C(12000000000) || frames != GW_FRAMES) frames = 0;
    const gc_sender *top = &totals->senders[totals->top];
    gw_cost first = {.id = top->tid, .wake_ns = top->ns, .wakes = top->n};
    gw_cost other = {0}, busy = {0}, candidate = {0};
    gw_cost incumbent = {0}, rank = {0};
    gw_slot *sender = NULL, *selected = NULL, *prior = NULL;
    unsigned count = 0, index = 0, prior_index = 0, stalled = 0;
    for (gw_slot *w = gw_list; w; w = w->next) {
        uint64_t cpu = (report || observe) ? gc_time_ns(w->clock) : 0;
        uint64_t ns = valid ? gw_delta(w->step_cpu, cpu, span, dt) : 0;
        w->step_cpu = cpu;
        uint64_t evidence = atomic_exchange_explicit(&w->evidence, 0, memory_order_relaxed);
        unsigned checks = evidence & 4095, active = (evidence >> 12) & 4095;
        unsigned strong = (evidence >> 24) & 4095;
        uint64_t us = evidence >> 36;
        gw_reason.work_us += us;
        gw_checks += checks;
        gw_working += active;
        uint64_t full = 0;
        if (report) {
            full = gw_delta(w->previous, cpu, frames, wall);
            w->previous = cpu;
            if (full) ++count;
            if (full > busy.cpu_ns) busy = (gw_cost){.id = w->id, .cpu_ns = full};
            if (w->id == first.id) { sender = w; first.cpu_ns = full; }
        }
        for (unsigned j = 0; j < GC_SENDERS && s->senders[j].tid; ++j) {
            const gc_sender *v = &s->senders[j];
            if (v->tid != w->id) continue;
            gw_cost cost = {w->id, ns, v->ns, v->n};
            const gc_sender *all = &totals->senders[j];
            if (report && w->id != first.id && all->ns > other.wake_ns)
                other = (gw_cost){w->id,full,all->ns,all->n};
            // A relay with long elapsed waits can hide the actual worker.
            // Rank only recurrent senders doing measurable CPU work.
            if (permit && gw_recurrent(s->slow_frames[j], s->slow)) {
                if (passed < 1) passed = 1;
                if (!gw_eligible(cost, GW_STEP)) break;
                if (passed < 2) passed = 2;
                if (!gw_covered(v->n,checks)) break;
                if (passed < 3) passed = 3;
                int bursts = !gw_supported(v->n,checks,active,us);
                if (bursts && !gw_bursts(v->n,checks,active,us,strong)) break;
                if (passed < 4) passed = 4;
                if (gw_stalled(s->slow_frames[j], s->slow_excess[j])) {
                    ++stalled;
                    break;
                }
                gw_cost score = gw_rank(cost, s->slow, s->slow_excess[j]);
                if (bursts) ++gw_reason.bursts;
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
    unsigned late = totals->slow_frames[totals->top];
    // One outcome per 30 frames, including the four decisions between
    // reports. On rejection show the furthest gate any sender reached.
    if (!requested || !probe || gw_refused) ++gw_reason.off;
    else if (!observe) ++gw_reason.heat;
    else if (!permit) ++gw_reason.gpu;
    else if (gw_choice.cooldown) ++gw_reason.cooling;
    else if (!valid || s->n < GW_STEP-1) ++gw_reason.invalid;
    else if (s->slow < 3) ++gw_reason.quiet;
    else if (selected) { ++gw_reason.selected; gw_reason.last = candidate.id; }
    else if (passed == 4) ++gw_reason.stall;
    else if (passed == 3) ++gw_reason.overlap;
    else if (passed == 2) ++gw_reason.coverage;
    else if (passed == 1) ++gw_reason.cpu;
    else ++gw_reason.late;
    unsigned cooling = gw_choice.cooldown;
    uint64_t chosen = gw_pick(&gw_choice, candidate, permit && valid,
                              cap, s->n, s->slow, thermal, heat, gpu_ms);
    if (!cooling && gw_choice.cooldown) ++gw_reason.regress;
    gw_choice.bridged = bridge && chosen;
    // A resumed presenter closes a transient trial even if the regular
    // policy independently selected the same worker.
    if (gw_trial_on) gw_restore();
    gw_apply(chosen ? selected : NULL);
    gw_help_permit = permit && valid && s->n >= GW_STEP-1;
    atomic_store_explicit(&gw_probing, observe && !gw_refused && !gw_choice.cooldown, memory_order_relaxed);
    uint64_t active = gw_active ? gw_active->id : 0;
    if (previous && active != previous) ++gw_reverts;
    if (active) ++gw_trials;
    if (!report) { pthread_mutex_unlock(&gw_lock); return; }
    unsigned trials = gw_trials, reverts = gw_reverts, checks = gw_checks, working = gw_working;
    gw_reasons r = gw_reason;
    gw_reason = (gw_reasons){0};
    gw_checks = gw_working = gw_trials = gw_reverts = 0;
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
        "stalled_senders=%u trial_pairs=%u reference_slow=%u decision_span=%u "
        "probe_n=%u probe_active=%u active_steps=%u restores=%u probe_cpu_ms=%.3f "
        "skip_off=%u skip_heat=%u skip_gpu=%u skip_cool=%u skip_gap=%u skip_quiet=%u "
        "skip_late=%u skip_cpu=%u skip_cover=%u skip_work=%u skip_stall=%u "
        "eligible_steps=%u last_eligible=%llu regressions=%u cpu_bursts=%u",
        (unsigned long long)frame, cap, count, (unsigned long long)frames,
        (unsigned long long)busy.id, busy.cpu_ns*ms, (unsigned long long)first.id, first.cpu_ns*ms,
        (unsigned long long)other.id, other.cpu_ns*ms, other.wake_ns*ms,
        (unsigned long long)before, (unsigned long long)after, requested, (unsigned long long)gw_extra,
        (unsigned long long)active, refused, thermal, (double)heat, gpu_ms, cooldown, late,
        (unsigned long long)candidate.id, candidate.cpu_ns*1e-6/GW_STEP, selected_late,
        (unsigned long long)leader, (unsigned long long)previous, (unsigned long long)active_mask,
        bridge && chosen, selected_late ? excess * 1e-6 / selected_late : 0.0,
        stalled, pairs, reference, (unsigned)GW_STEP, checks, working, trials, reverts,
        r.work_us*1e-3, r.off, r.heat, r.gpu, r.cooling, r.invalid, r.quiet, r.late, r.cpu,
        r.coverage, r.overlap, r.stall, r.selected, (unsigned long long)r.last, r.regress, r.bursts);
}
