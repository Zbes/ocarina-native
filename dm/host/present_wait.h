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
// A worker may wake the main thread immediately after a much longer
// wait of its own. Keep the eight most recent substantial waits, plus
// the latest long wait even across a flurry of short handoffs. These
// timestamps and guest ids belong to the worker, never to another TLS.
typedef struct { uint64_t start, end, sender; unsigned kind; } pw_block;
typedef struct { pw_block recent[8], large; unsigned head; } pw_history;
typedef struct {
    uint64_t span, cpu_plus_one, dependency, blocked;
    // A sample taken after a wait began cannot stand in for a full CPU delta.
    uint64_t tail_ns, tail_cpu_plus_one;
    unsigned kind;
    // Compare this temporary trial with the actual signalling guest.
    uint64_t trial_tid, trial_ns;
} pw_chain;
static inline void pw_remember(pw_history *h, unsigned kind, uint64_t start,
                               uint64_t end, uint64_t sender) {
    if (!start || end<=start || end-start<500000 || !kind || kind>=PW_END) return;
    pw_block b = {start,end,sender,kind};
    h->recent[h->head++ & 7u]=b;
    if (end-start>=33333334) h->large=b;
}
// CPU covers the full main-thread wait, not the smaller part of that
// wait overlapping a particular presenter. Unknown clocks stay unknown.
static inline pw_chain pw_trace(const pw_history *h, uint64_t start,
                                uint64_t end, uint64_t cpu_plus_one) {
    if (!start || end<=start) return (pw_chain){0};
    pw_chain r={.span=end-start,.cpu_plus_one=cpu_plus_one};
    for (unsigned i=0;i<9;++i) {
        pw_block b=i==8 ? h->large : h->recent[i];
        uint64_t lo=b.start>start ? b.start : start;
        uint64_t hi=b.end<end ? b.end : end;
        if (hi<=lo || hi-lo<=r.blocked) continue;
        r.blocked=hi-lo;
        r.dependency=b.sender;
        r.kind=b.kind;
    }
    return r;
}
typedef struct {
    uint64_t wall, cpu, wait[4], secondary_tid, secondary_ns, lost;
    pw_chain chain;
    uint64_t help;
} pw_producer;
static inline const char *pw_producer_kind(const pw_producer *p) {
    if (!p->wall) return "unknown";
    if (p->secondary_ns > p->wall/2) return "secondary";
    if (p->cpu > p->wall/2) return "cpu";
    if (p->wait[0]+p->wait[1]+p->wait[2]+p->wait[3] > p->wall/2) return "wait";
    return "mixed";
}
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
    p->chain = (pw_chain){0};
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
