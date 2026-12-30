// Waits on the presenting thread between consecutive presents. Only its
// owner writes this sample. A signaller writes timestamps to the waiter's
// scheduler record under G, never through the presenter's TLS pointer.
#pragma once
#include <stdint.h>

// First four kinds match the scheduler's block() kinds.
enum { PW_LOCK=1, PW_COND, PW_ADDRESS, PW_SYNC, PW_SLEEP, PW_NATIVE, PW_END };
enum { PW_RETURN, PW_TIMEOUT, PW_CANCEL };
// The only external clock sampled is the guest main thread's registered
// clock. Attribute this interval only when that same thread wakes us.
typedef struct {
    uint64_t wall, cpu, owner, wait[4], long_signals;
} pw_point;
typedef struct {
    uint64_t wall, cpu, wait[4], secondary_tid, secondary_ns, lost;
} pw_producer;
static inline pw_producer pw_delta(pw_point a, pw_point b) {
    if (!a.owner || a.owner != b.owner || !a.cpu || b.cpu < a.cpu ||
        b.wall <= a.wall || b.long_signals < a.long_signals) return (pw_producer){0};
    pw_producer p = {.wall = b.wall-a.wall, .cpu = b.cpu-a.cpu};
    for (int i = 0; i < 4; ++i) {
        if (b.wait[i] < a.wait[i]) return (pw_producer){0};
        p.wait[i] = b.wait[i]-a.wait[i];
    }
    return p;
}
// The game clock stores time beyond the first 2 ms of each address wait.
// Restrict the secondary wake to the part overlapping our observation.
static inline void pw_secondary(pw_producer *p, uint64_t lo, uint64_t hi,
                                uint64_t tid, uint64_t start, uint64_t excess) {
    if (!p->wall || !tid || !excess || hi <= lo || start > UINT64_MAX-2000000) return;
    start += 2000000;
    if (start >= hi) return;
    uint64_t end = excess > hi-start ? hi : start+excess;
    if (start < lo) start = lo;
    if (end <= start || end-start <= p->secondary_ns) return;
    p->secondary_tid = tid;
    p->secondary_ns = end-start;
}
typedef struct {
    uint64_t ns[PW_END], peak, sender, before_signal, after_signal;
    uint64_t native_start;
    unsigned n, timeouts, kind, reason, api_depth;
    pw_producer producer;
} pw_stats;

static inline int pw_active(const pw_stats *s) {
    return s && !s->api_depth && !s->native_start;
}

static inline void pw_record(pw_stats *s, unsigned kind, uint64_t start, uint64_t end,
                             uint64_t signal_at, uint64_t sender, unsigned reason) {
    if (!pw_active(s) || !start || end <= start || kind < PW_LOCK || kind >= PW_END) return;
    uint64_t ns = end - start;
    s->ns[kind] += ns;
    ++s->n;
    s->timeouts += reason == PW_TIMEOUT;
    if (ns <= s->peak) return;
    int signaled = signal_at >= start && signal_at <= end && reason != PW_TIMEOUT;
    s->peak = ns;
    s->producer = (pw_producer){0};
    s->kind = kind;
    s->reason = reason;
    s->sender = signaled ? sender : 0;
    s->before_signal = signaled ? signal_at - start : 0;
    s->after_signal = signaled ? end - signal_at : 0;
}

// Native waits can nest. Only the outermost wait owns the elapsed time.
static inline void pw_native_end(pw_stats *s, uint64_t end) {
    uint64_t start = s->native_start;
    s->native_start = 0;
    pw_record(s, PW_NATIVE, start, end, 0, 0, PW_RETURN);
}
