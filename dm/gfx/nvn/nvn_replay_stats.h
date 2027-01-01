// Single replay worker, nanoseconds. Boundaries are the ends of consecutive
// present pacing calls. This is the worker's timeline, overlapping both the
// game and GPU. In particular, queue age is NOT another slice to add.
#pragma once
#include <stdint.h>
#include "nvn_signal_lab.h"

// A single sleep can have several blocked queue heads. Charge the interval
// only once; simultaneous causes go into mixed, never any single category.
enum { NQ_WAIT_MAPPED = 1, NQ_WAIT_GPU_EVENT = 2, NQ_WAIT_RECEIPT = 4 };

// CPU-side elapsed times on the sole replay worker. Enter (mutex, pool,
// prepare, gfx_enter) precedes the existing command/present measurement.
// The four command slices partition command time including descheduling.
typedef struct {
    uint64_t enter, begin, poll, execute, commit, packets, in_node;
} nq_phase_cost;

static inline void nq_command_split(nq_phase_cost *p, uint64_t begin, uint64_t poll,
                                     uint64_t execute, uint64_t commit, uint64_t wall, int in_node) {
    ++p->packets;
    if (in_node) ++p->in_node;
    if (poll < begin || execute < poll || commit < execute || commit - begin > wall) return;
    p->begin += poll - begin;
    p->poll += execute - poll;
    p->execute += commit - execute;
    p->commit += wall - (commit - begin);
}

typedef struct {
    nq_phase_cost phases;
    uint64_t queued_frame;
    uint64_t commands, commands_cpu, present, present_cpu, pace, pace_cpu;
    uint64_t empty, blocked;
    uint64_t mapped, gpu_event, receipt, mixed, poll_timeouts;
    uint64_t mapped_api, mapped_gpu, mapped_ordered, mapped_scan, mapped_scan_timeout;
    uint64_t mapped_fast, mapped_relaxed;
    uint64_t progress_wakes, extra_wakes, filtered_signals, merged_signals, lookup_skips;
    uint64_t turns_saved, mapped_api_ns, mapped_gpu_ns, mapped_ordered_ns, mapped_scan_ns;
    uint64_t wake_ns, wake_count;
    uint64_t multi_ns, multi_parks, multi_heads, multi_timeouts, multi_relaxed;
    uint64_t multi_wakes, multi_submits, multi_wake_ns;
    uint64_t multi_rechecks, multi_hits, multi_direct, multi_notified;
    uint64_t multi_feed_ns, multi_latch_ns;
    nq_signal_cost signal;
} nq_replay_frame;

// The worker owns dequeue and GPU issue. Only a mapped-only head set
// without pending writers can be reused. A callback may latch one or
// several of those heads. A newly runnable queue can precede all of them.
enum { NQ_RECHECK_MAX = 8 };
static inline int nq_same_heads(unsigned heads, int known, int held, uint64_t before, uint64_t now) {
    return heads > 1 && heads <= NQ_RECHECK_MAX && known && !held &&
           before == now && now != UINT64_MAX;
}
static inline int nq_can_recheck(unsigned heads, int known, int timeout, int held,
                                 uint64_t published, uint64_t before, uint64_t now) {
    return timeout && !published && nq_same_heads(heads,known,held,before,now);
}
static inline int nq_can_dispatch(unsigned heads, int known, int held, uint64_t published,
                                  int added, uint64_t before, uint64_t now) {
    return published && !added && nq_same_heads(heads,known,held,before,now);
}

// Unsignalled stores can release a mapped word. Give short waits two
// earlier opportunities to observe them, then revert to the 1 ms tick.
// A pending GPU write needs its callback, not more frequent polling.
static inline long nq_poll_ns(unsigned reasons, uint64_t elapsed) {
    if (!(reasons & NQ_WAIT_MAPPED)) return 1000000;
    return elapsed < 250000 ? 250000 : elapsed < 750000 ? 500000 : 1000000;
}

// Track each queue, since a producer can rotate through many event words.
// An ordered release requires replaying another job (enqueue wakes replay).
// A callback latches and signals directly. A single plain-store observation
// revokes the hint; keep the last such word conservative even after training.
enum { NQ_MULTI_CONFIRM = 8 };
typedef struct { uintptr_t scanned; unsigned notified; } nq_multi_history;
static inline void nq_multi_release(nq_multi_history *h, uintptr_t key, int latched, uint64_t fence) {
    if (!latched && !fence) {
        h->notified = 0;
        h->scanned = key;
    } else if (h->notified < NQ_MULTI_CONFIRM) ++h->notified;
}
static inline int nq_multi_ready(const nq_multi_history *h, uintptr_t key) {
    return h->notified == NQ_MULTI_CONFIRM && key != h->scanned;
}

// Only relax a pure mapped sleep if every blocked head qualifies. Keep
// the 1 ms ceiling and a 500 us first check in case a writer changes.
static inline long nq_multi_poll_ns(nq_replay_frame *f, int all_ready, uint64_t elapsed) {
    if (!all_ready || elapsed >= 750000) return nq_poll_ns(NQ_WAIT_MAPPED, elapsed);
    long tick = elapsed < 500000 ? 500000 : 1000000;
    if (tick > nq_poll_ns(NQ_WAIT_MAPPED, elapsed)) ++f->multi_relaxed;
    return tick;
}

// After repeated callback releases without a plain store, let the
// notification end short multi-head sleeps. Still poll within 1 ms for
// stores without a callback. Ordered releases alone cannot train this.
enum { NQ_NOTIFY_CONFIRM = 32 };
static inline unsigned nq_event_sample(unsigned streak, int latched, uint64_t fence) {
    if (!latched) return fence ? streak : 0;
    return streak < NQ_NOTIFY_CONFIRM ? streak + 1 : NQ_NOTIFY_CONFIRM;
}
static inline long nq_event_poll_ns(nq_replay_frame *f, int all_ready, int safe,
                                    unsigned streak, uint64_t elapsed) {
    if (all_ready && safe && streak == NQ_NOTIFY_CONFIRM && elapsed < 500000) {
        ++f->multi_notified;
        ++f->multi_relaxed;
        return 1000000;
    }
    return nq_multi_poll_ns(f, all_ready, elapsed);
}

// C/E: after two timed rescans of the same trained set, reduce redundant
// mutex acquisitions. API/GPU signals and new runnable queues still wake
// replay immediately. Plain mapped stores always get a bounded recheck,
// and observing one revokes training. Never use this for mixed waits.
static inline long nq_signal_poll_ns(long base, int enabled, int trained, int safe,
                                     unsigned streak, unsigned rechecks) {
    return enabled && trained && safe && streak==NQ_NOTIFY_CONFIRM && rechecks>=2 &&
        base==1000000 ? 2000000 : base;
}

// A subset of mapped time, once per actual sleep, never once per queue.
// A timeout can race a publication before the mutex is reacquired.
static inline void nq_multi_park(nq_replay_frame *f, unsigned heads, uint64_t start,
                                uint64_t end, int timeout, uint64_t published, int submit) {
    f->multi_ns += end - start;
    ++f->multi_parks;
    f->multi_heads += heads;
    if (timeout) ++f->multi_timeouts;
    if (published && published >= start && end >= published) {
        ++f->multi_wakes;
        if (submit) ++f->multi_submits;
        f->multi_wake_ns += end - published;
    }
}

// Account only sleep before the first publication, carrying over timeouts
// that rechecked the identical blocked heads. This excludes wake latency.
// A publication is an observation, not proof of who caused the delay.
static inline void nq_multi_lead(nq_replay_frame *f, uint64_t prior, uint64_t start,
                                uint64_t end, uint64_t published, int submit) {
    if (!published || published < start || published > end) return;
    uint64_t lead=prior+(published-start);
    if (submit) f->multi_feed_ns+=lead;
    else f->multi_latch_ns+=lead;
}

// One condition variable, one replay worker. A signalled worker cannot
// begin its next wait until it reacquires nq_mu and clears this state.
// Filter unrelated notifications only for trained mapped-only multi waits.
// A GPU progress notification can expose a plain write, so it always
// requests a scan unless another wake is already in flight.
enum { NQ_WAKE_READY = 1, NQ_WAKE_PROGRESS, NQ_WAKE_OTHER };
typedef struct { unsigned trained, first, filtered, merged; } nq_wake_state;
static inline int nq_wake_note(nq_wake_state *s, unsigned kind) {
    if (s->trained && kind == NQ_WAKE_OTHER) {
        ++s->filtered;
        return 0;
    }
    if (s->trained && s->first) {
        ++s->merged;
        return 0;
    }
    if (!s->first) s->first = kind;
    return 1;
}
static inline void nq_wake_stats(nq_replay_frame *f, const nq_wake_state *s) {
    f->progress_wakes += s->first == NQ_WAKE_PROGRESS;
    f->extra_wakes += s->first == NQ_WAKE_OTHER;
    f->filtered_signals += s->filtered;
    f->merged_signals += s->merged;
}

// A guest can mix explicit notifications and plain stores, even on one
// address. This worker-local table remembers only how a wait ended. Its
// tags are never dereferenced or logged. No hint can satisfy a predicate.
typedef struct { uintptr_t tag; unsigned callbacks; } nq_word_hint;
typedef struct { nq_word_hint slots[32]; } nq_poll_history;

static inline nq_word_hint *nq_word_slot(nq_poll_history *history, uintptr_t key) {
    return &history->slots[((key >> 2) ^ (key >> 8) ^ (key >> 14)) & 31];
}

// Attribute only sleeps with one unambiguous mapped head. A queue may
// stay blocked while other queues do work, which is not sleep time. A
// wait spanning windows contributes its sleeps in its retirement window.
static inline void nq_wait_cost(nq_replay_frame *f, int latched, uint64_t fence, uint64_t ns) {
    if (latched) {
        if (fence) f->mapped_gpu_ns += ns;
        else f->mapped_api_ns += ns;
    } else if (fence) f->mapped_ordered_ns += ns;
    else f->mapped_scan_ns += ns;
}

// Called once at retirement if the node ever saw an unmet mapped word.
// A later queued WRITE can authorize ordered encoding without a callback.
// A scan only tells us how the value was observed, not who wrote it.
static inline void nq_mapped_release(nq_poll_history *history, nq_replay_frame *f,
                                     uintptr_t key, int latched, uint64_t fence,
                                     int after_timeout) {
    nq_word_hint *h = nq_word_slot(history, key);
    if (latched) {
        if (fence) ++f->mapped_gpu;
        else ++f->mapped_api;
        if (h->tag != key) *h = (nq_word_hint){key, 1};
        else if (h->callbacks < 3) ++h->callbacks;
    } else if (fence) {
        ++f->mapped_ordered;
    } else {
        ++f->mapped_scan;
        if (after_timeout) ++f->mapped_scan_timeout;
        *h = (nq_word_hint){key, 0};
    }
}

// Advance the first check for a word seen by scanning. After three
// consecutive notifications allow a longer initial sleep: a publisher
// signals the condition immediately. Keep the bounded fallback for
// addresses that change use. Never extend the steady-state 1 ms tick.
static inline long nq_word_poll_ns(nq_poll_history *history, nq_replay_frame *f,
                                  uintptr_t key, uint64_t elapsed) {
    nq_word_hint *h = nq_word_slot(history, key);
    if (key && h->tag == key) {
        if (!h->callbacks && elapsed < 125000) {
            ++f->mapped_fast;
            return 125000;
        }
        if (h->callbacks >= 3 && elapsed < 250000) {
            ++f->mapped_relaxed;
            return 500000;
        }
    }
    return nq_poll_ns(NQ_WAIT_MAPPED, elapsed);
}

static inline void nq_replay_park(nq_replay_frame *f, unsigned reasons, uint64_t ns, int timeout) {
    if (!reasons) { f->empty += ns; return; }
    f->blocked += ns;
    if (reasons == NQ_WAIT_MAPPED) f->mapped += ns;
    else if (reasons == NQ_WAIT_GPU_EVENT) f->gpu_event += ns;
    else if (reasons == NQ_WAIT_RECEIPT) f->receipt += ns;
    else f->mixed += ns;
    if (timeout) ++f->poll_timeouts;
}

// A present's enqueue-side frame tag can differ from the command tags
// before it, particularly when multiple queues are active.
typedef struct {
    uint64_t queued_frame, interval, age, cmd_cpu, present, pace, empty, blocked;
    uint64_t feed, latch;
    nq_phase_cost phases;
} nq_replay_peak;

typedef struct {
    nq_replay_peak peak;
    uint64_t oldest_frame;
    nq_replay_frame sum;
    uint64_t elapsed, queue_age, queue_peak;
    unsigned samples, missed;
} nq_replay_window;

typedef struct {
    nq_replay_frame frame;
    nq_replay_window window;
    nq_replay_peak stall;
    uint64_t next_stall;
    uint64_t end, epoch;
} nq_replay_stats;

// Wall and CPU clocks have slightly different sampling boundaries.
static inline uint64_t nq_offcpu(uint64_t wall, uint64_t cpu) {
    return wall > cpu ? wall - cpu : 0;
}

static inline int nq_replay_finish(nq_replay_stats *s, uint64_t epoch, uint64_t now,
                                    uint64_t queued, uint64_t started, nq_replay_window *out) {
    nq_replay_frame *f = &s->frame;
    nq_replay_window *w = &s->window;
    s->stall.interval = 0;
    // A pause can affect both an in-flight interval and older queued presents.
    if (!s->end || s->epoch != epoch || now <= s->end || !queued || queued > started ||
        started > now || f->commands > now - s->end || f->present > now - s->end ||
        f->pace > now - s->end) {
        ++w->missed;
    } else {
        ++w->samples;
        w->elapsed += now - s->end;
        w->queue_age += started - queued;
        uint64_t age = started - queued, interval = now - s->end;
        if (age > w->queue_peak) {
            w->queue_peak = age;
            w->oldest_frame = f->queued_frame;
        }
        // Report an early sample even if play ends before the window
        // closes. Keep the longest interval regardless of the rate limit.
        int slow = (age >= 100000000 || interval >= 100000000) && now >= s->next_stall;
        if (slow || interval > w->peak.interval) {
            nq_replay_peak sample = { f->queued_frame, interval, age, f->commands_cpu, f->present,
                                      f->pace, f->empty, f->blocked, f->multi_feed_ns, f->multi_latch_ns, f->phases };
            if (interval > w->peak.interval) w->peak = sample;
            if (slow) {
                s->stall = sample;
                s->next_stall = now + 250000000;
            }
        }
        w->sum.phases.enter += f->phases.enter;
        w->sum.phases.begin += f->phases.begin;
        w->sum.phases.poll += f->phases.poll;
        w->sum.phases.execute += f->phases.execute;
        w->sum.phases.commit += f->phases.commit;
        w->sum.phases.packets += f->phases.packets;
        w->sum.phases.in_node += f->phases.in_node;
        w->sum.commands += f->commands;
        w->sum.commands_cpu += f->commands_cpu;
        w->sum.present += f->present;
        w->sum.present_cpu += f->present_cpu;
        w->sum.pace += f->pace;
        w->sum.pace_cpu += f->pace_cpu;
        w->sum.empty += f->empty;
        w->sum.blocked += f->blocked;
        w->sum.mapped += f->mapped;
        w->sum.gpu_event += f->gpu_event;
        w->sum.receipt += f->receipt;
        w->sum.mixed += f->mixed;
        w->sum.poll_timeouts += f->poll_timeouts;
        w->sum.mapped_api += f->mapped_api;
        w->sum.mapped_gpu += f->mapped_gpu;
        w->sum.mapped_ordered += f->mapped_ordered;
        w->sum.mapped_scan += f->mapped_scan;
        w->sum.mapped_scan_timeout += f->mapped_scan_timeout;
        w->sum.progress_wakes += f->progress_wakes;
        w->sum.extra_wakes += f->extra_wakes;
        w->sum.filtered_signals += f->filtered_signals;
        w->sum.merged_signals += f->merged_signals;
        w->sum.lookup_skips += f->lookup_skips;
        w->sum.mapped_fast += f->mapped_fast;
        w->sum.mapped_relaxed += f->mapped_relaxed;
        w->sum.turns_saved += f->turns_saved;
        w->sum.mapped_api_ns += f->mapped_api_ns;
        w->sum.mapped_gpu_ns += f->mapped_gpu_ns;
        w->sum.mapped_ordered_ns += f->mapped_ordered_ns;
        w->sum.mapped_scan_ns += f->mapped_scan_ns;
        w->sum.wake_ns += f->wake_ns;
        w->sum.wake_count += f->wake_count;
        w->sum.multi_ns += f->multi_ns;
        w->sum.multi_parks += f->multi_parks;
        w->sum.multi_heads += f->multi_heads;
        w->sum.multi_timeouts += f->multi_timeouts;
        w->sum.multi_relaxed += f->multi_relaxed;
        w->sum.multi_wakes += f->multi_wakes;
        w->sum.multi_submits += f->multi_submits;
        w->sum.multi_wake_ns += f->multi_wake_ns;
        w->sum.multi_rechecks += f->multi_rechecks;
        w->sum.multi_hits += f->multi_hits;
        w->sum.multi_direct += f->multi_direct;
        w->sum.multi_notified += f->multi_notified;
        w->sum.multi_feed_ns += f->multi_feed_ns;
        w->sum.multi_latch_ns += f->multi_latch_ns;
        nq_signal_merge(&w->sum.signal,&f->signal);
    }
    s->end = now;
    s->epoch = epoch;
    *f = (nq_replay_frame){0};
    if (w->samples + w->missed < 300) return 0;
    *out = *w;
    *w = (nq_replay_window){0};
    return 1;
}
