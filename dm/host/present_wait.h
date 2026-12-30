// Waits on the presenting thread between consecutive presents. Only its
// owner writes this sample. A signaller writes timestamps to the waiter's
// scheduler record under G, never through the presenter's TLS pointer.
#pragma once
#include <stdint.h>

// First four kinds match the scheduler's block() kinds.
enum { PW_LOCK=1, PW_COND, PW_ADDRESS, PW_SYNC, PW_SLEEP, PW_NATIVE, PW_END };
enum { PW_RETURN, PW_TIMEOUT, PW_CANCEL };
typedef struct {
    uint64_t ns[PW_END], peak, sender, before_signal, after_signal;
    uint64_t native_start;
    unsigned n, timeouts, kind, reason, api_depth;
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
