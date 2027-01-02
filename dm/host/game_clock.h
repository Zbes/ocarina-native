// Guest main-thread accounting, sampled once per game frame. The main guest and
// its address signaller serialize wait updates under the scheduler lock.
// The presenter never acquires that lock.
#pragma once
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>

enum { GC_WAITS = 4 }; // lock, condition, address, synchronization
// Only waits over 2 ms go through this bounded history. The scheduler
// publishes one record under the existing sequence; attribution and
// ranking are done by the presenter, never while holding the scheduler lock.
enum { GC_HISTORY = 16, GC_SENDERS = 32 };
typedef struct { uint64_t tid, start, excess; } gc_wake;
typedef struct { uint64_t tid, ns, n; } gc_sender;
typedef struct {
    _Atomic unsigned seq;
    _Atomic int live;
    _Atomic clockid_t clock;
    _Atomic uint64_t owner, start, total[GC_WAITS];
    _Atomic unsigned kind;
    _Atomic uint64_t signal_at, after_signal, signals, timeouts;
    _Atomic uint64_t long_ns, long_signals;
    struct { _Atomic uint64_t tid, start, excess; } recent[GC_HISTORY];
} gc_source;
typedef struct {
    uint64_t owner, wall, cpu, wait[GC_WAITS];
    uint64_t after_signal, signals, timeouts, long_ns, long_signals;
    gc_wake recent[GC_HISTORY];
} gc_point;
typedef struct {
    uint64_t wall, cpu, offcpu, wait[GC_WAITS], slow_cpu, slow_off;
    uint64_t after_signal, signals, timeouts, slow_address, slow_resume;
    uint64_t long_ns, long_signals;
    unsigned n, slow, missed, cpu_over;
    gc_sender senders[GC_SENDERS];
    uint64_t slow_excess[GC_SENDERS];   // attributed excess on late frames only
    unsigned slow_frames[GC_SENDERS];  // at most one vote per sender per late frame
    uint64_t wake_total, wake_lost;
    unsigned top;
} gc_stats;
typedef struct {
    gc_point prev;
    uint64_t frame, epoch, valid_from;
    gc_stats stats;
} gc_window;

// Publish the clock id, never a pthread pointer. Thread shutdown invalidates
// outstanding samples. A new owner starts a new series even after tid reuse.
static inline void gc_open(gc_source *s, clockid_t id) {
    ++s->seq;
    ++s->owner;
    s->clock = id;
    for (int i=0; i<GC_WAITS; ++i) s->total[i] = 0;
    s->start = 0;
    s->signal_at = s->after_signal = s->signals = s->timeouts = 0;
    s->long_ns = s->long_signals = 0;
    s->live = 1;
    ++s->seq;
}
static inline void gc_close(gc_source *s) {
    ++s->seq;
    s->live = 0;
    ++s->seq;
}
static inline void gc_enter(gc_source *s, unsigned kind, uint64_t at) {
    ++s->seq;
    s->kind = kind;
    s->start = at;
    ++s->seq;
}
// Time beyond 2 ms while waiting for the signal, including timeout paths.
// Split this excess at frame boundaries just like the total wait.
static inline uint64_t gc_excess(uint64_t start, uint64_t end) {
    return start && end > start && end - start > 2000000 ? end - start - 2000000 : 0;
}
// Mark the instant the address wait is satisfied. Time until return
// includes scheduling, reacquiring the lock and priority handoff.
static inline void gc_signal_from(gc_source *s, uint64_t at, uint64_t tid) {
    if (!s->start || s->kind != 3 || s->signal_at || at < s->start) return;
    ++s->seq;
    s->signal_at = at;
    ++s->signals;
    uint64_t excess = gc_excess(s->start, at);
    if (excess) {
        unsigned i = s->long_signals % GC_HISTORY;
        s->recent[i].tid = tid;
        s->recent[i].start = s->start;
        s->recent[i].excess = excess;
        ++s->long_signals;
    }
    ++s->seq;
}
static inline void gc_signal(gc_source *s, uint64_t at) { gc_signal_from(s, at, 0); }
static inline void gc_finish(gc_source *s, uint64_t at, int timed_out) {
    ++s->seq;
    uint64_t start = s->start;
    unsigned k = s->kind;
    if (start && at >= start && k && k <= GC_WAITS)
        s->total[k-1] += at - start;
    if (s->signal_at && at >= s->signal_at) s->after_signal += at - s->signal_at;
    if (k == 3) {
        uint64_t excess = gc_excess(start, s->signal_at ? s->signal_at : at);
        if (excess) s->long_ns += excess;
        if (timed_out) ++s->timeouts;
    }
    s->signal_at = 0;
    s->start = 0;
    ++s->seq;
}
static inline void gc_leave(gc_source *s, uint64_t at) { gc_finish(s, at, 0); }
static inline uint64_t gc_time_ns(clockid_t id) {
    struct timespec ts;
    if (clock_gettime(id, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}
static inline int gc_read(gc_source *s, gc_point *out) {
    for (int attempt=0; attempt<2; ++attempt) {
        unsigned seq = s->seq;
        if ((seq & 1u) || !s->live) continue;
        gc_point p = {0};
        p.owner = s->owner;
        p.cpu = gc_time_ns(s->clock);
        p.wall = gc_time_ns(CLOCK_MONOTONIC);
        for (int i=0; i<GC_WAITS; ++i) p.wait[i] = s->total[i];
        uint64_t start = s->start;
        unsigned k = s->kind;
        uint64_t signal_at = s->signal_at;
        p.after_signal = s->after_signal;
        p.signals = s->signals;
        p.timeouts = s->timeouts;
        p.long_ns = s->long_ns;
        p.long_signals = s->long_signals;
        for (unsigned i=0; i<GC_HISTORY && i<p.long_signals; ++i) {
            p.recent[i] = (gc_wake){s->recent[i].tid, s->recent[i].start, s->recent[i].excess};
        }
        if (seq != s->seq || !p.wall || !p.cpu) continue;
        // Split an ongoing wait at the sampling boundary, once per interval.
        if (start && start < p.wall && k && k <= GC_WAITS) p.wait[k-1] += p.wall-start;
        if (signal_at && signal_at < p.wall) p.after_signal += p.wall-signal_at;
        if (k == 3) p.long_ns += gc_excess(start, signal_at ? signal_at : p.wall);
        *out = p;
        return 1;
    }
    *out = (gc_point){0};
    return 0;
}

// Attribute excess to the guest thread that signalled the wait. This is
// elapsed wait time, not CPU time spent by that thread. Unlike long_ns
// (split at frame boundaries), charge each wait only at the signal.
static inline void gc_attribute(gc_stats *s, const gc_point *p, uint64_t first, uint64_t since, int slow) {
    uint32_t seen = 0;
    _Static_assert(GC_SENDERS <= 32, "sender bitmap");
    if (p->long_signals - first > GC_HISTORY) {
        s->wake_lost += p->long_signals - first - GC_HISTORY;
        first = p->long_signals - GC_HISTORY;
    }
    for (uint64_t seq=first; seq<p->long_signals; ++seq) {
        gc_wake r = p->recent[seq % GC_HISTORY];
        if (!r.tid || r.start < since || !r.excess) { ++s->wake_lost; continue; }
        unsigned i = 0;
        while (i<GC_SENDERS && s->senders[i].tid && s->senders[i].tid != r.tid) ++i;
        if (i==GC_SENDERS) { ++s->wake_lost; continue; }
        gc_sender *v = &s->senders[i];
        if (slow) s->slow_excess[i] += r.excess;
        if (slow && !(seen & (UINT32_C(1) << i))) {
            seen |= UINT32_C(1) << i;
            ++s->slow_frames[i];
        }
        v->tid = r.tid;
        v->ns += r.excess;
        ++v->n;
        if (v->ns > s->senders[s->top].ns) s->top = i;
        s->wake_total += r.excess;
    }
}

// A frame is slow past 9/8 of the cap's hold: 37.5 ms at the 30 cap,
// 28.125 ms at the 40 cap, where a one-refresh slip (33.3 ms) used to
// count as on time and the worker trial never saw the pressure. No cap
// (unlocked) keeps the 30-cap threshold.
static inline uint64_t gc_slow_ns(int cap) {
    return cap > 0 ? UINT64_C(9000000000) / ((unsigned)cap * 8) : 37500000;
}

static inline void gc_tick(gc_window *w, gc_point p, uint64_t frame, uint64_t epoch, int cap) {
    gc_point a = w->prev;
    int contiguous = w->epoch == epoch && frame == w->frame + 1;
    // Do not charge a signal covering a pause or missing sample.
    uint64_t since = w->valid_from;
    w->valid_from = p.wall;
    w->prev = p;
    w->frame = frame;
    w->epoch = epoch;
    gc_stats *s = &w->stats;
    if (!contiguous || !p.owner || p.owner != a.owner || !a.wall ||
        !p.cpu || !a.cpu || p.cpu < a.cpu || p.wall <= a.wall) { ++s->missed; return; }
    uint64_t wall = p.wall-a.wall, cpu = p.cpu-a.cpu, remaining = wall;
    for (int i=0; i<GC_WAITS; ++i) {
        if (p.wait[i] < a.wait[i] || p.wait[i]-a.wait[i] > remaining) { ++s->missed; return; }
        remaining -= p.wait[i]-a.wait[i];
    }
    // Clock reads are not simultaneous. Tolerate sub-millisecond skew only.
    if (p.after_signal < a.after_signal || p.after_signal-a.after_signal > p.wait[2]-a.wait[2] ||
        p.signals < a.signals || p.timeouts < a.timeouts ||
        p.long_ns < a.long_ns || p.long_signals < a.long_signals ||
        p.long_ns-a.long_ns > (p.wait[2]-a.wait[2]) - (p.after_signal-a.after_signal)) { ++s->missed; return; }
    if (cpu > wall + 500000) { ++s->missed; return; }
    if (cpu > wall) cpu = wall;
    w->valid_from = since ? since : a.wall;
    int slow = wall > gc_slow_ns(cap);
    gc_attribute(s, &p, a.long_signals, w->valid_from, slow);
    for (int i=0; i<GC_WAITS; ++i) s->wait[i] += p.wait[i]-a.wait[i];
    s->after_signal += p.after_signal-a.after_signal;
    s->signals += p.signals-a.signals;
    s->long_ns += p.long_ns-a.long_ns;
    s->long_signals += p.long_signals-a.long_signals;
    s->timeouts += p.timeouts-a.timeouts;
    ++s->n;
    s->wall += wall; s->cpu += cpu; s->offcpu += wall-cpu;
    s->cpu_over += cpu > 33333333;
    if (slow) {
        s->slow_address += p.wait[2]-a.wait[2];
        s->slow_resume += p.after_signal-a.after_signal;
        ++s->slow; s->slow_cpu += cpu; s->slow_off += wall-cpu;
    }
}
