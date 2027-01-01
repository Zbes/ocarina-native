// Only the CPU thread that publishes a matching NVN event contributes
// SyncWait history. Keep no guest pointers or thread identities. These
// spans overlap the replay timeline and are not additional frame cost.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t start, split, end;
    unsigned acquire;
} nq_client_span;
enum { NQ_SIGNAL_SLOTS = 4 };
typedef struct {
    nq_client_span spans[NQ_SIGNAL_SLOTS];
    unsigned next;
} nq_client_history;

static inline nq_client_history *nq_signal_thread(void) {
    static _Thread_local nq_client_history history;
    return &history;
}

// The receipt precedes the physical fence within a queue wait. Direct
// waits have no receipt. Use the same clock boundaries as sync_note.
static inline void nq_signal_note(nq_client_history *h, uint64_t start, uint64_t elapsed,
                                  uint64_t physical, unsigned kind) {
    if (!elapsed || start > UINT64_MAX - elapsed) return;
    uint64_t end=start+elapsed;
    if (physical > elapsed) physical=elapsed;
    uint64_t split=kind==3 ? end-physical : start;
    h->spans[h->next++ % NQ_SIGNAL_SLOTS]=(nq_client_span){start,split,end,kind==2};
}

typedef struct {
    uint64_t api, callback, api_ns, callback_ns;
    uint64_t receipt, fence, acquire;
    uint64_t relaxed, expired, scanned;
} nq_signal_cost;

// A sequence of timed rescans over unchanged heads is one wall span.
// Attribute the first matching publication once, only up to publication.
// Clip the publisher's recent sync spans to that same wall span. Short
// history can undercount. Unattributed time need not be CPU execution.
static inline void nq_signal_cost_add(nq_signal_cost *s, uint64_t start, uint64_t end,
                                      const nq_client_history *publisher) {
    if (end <= start) return;
    if (!publisher) { ++s->callback; s->callback_ns+=end-start; return; }
    ++s->api;
    s->api_ns+=end-start;
    for (unsigned i=0; i<NQ_SIGNAL_SLOTS; ++i) {
        const nq_client_span *p=&publisher->spans[(publisher->next-1u-i)%NQ_SIGNAL_SLOTS];
        uint64_t lo=p->start>start?p->start:start, hi=p->end<end?p->end:end;
        if (lo>=hi) continue;
        uint64_t mid=p->split<lo?lo:p->split>hi?hi:p->split;
        s->receipt+=mid-lo;
        if (p->acquire) s->acquire+=hi-mid;
        else s->fence+=hi-mid;
        end=lo;  // Never double-charge a nested or overlapping sample.
    }
}

static inline void nq_signal_merge(nq_signal_cost *a, const nq_signal_cost *b) {
    a->api+=b->api; a->callback+=b->callback;
    a->api_ns+=b->api_ns; a->callback_ns+=b->callback_ns;
    a->receipt+=b->receipt; a->fence+=b->fence; a->acquire+=b->acquire;
    a->relaxed+=b->relaxed; a->expired+=b->expired; a->scanned+=b->scanned;
}

static inline int nq_signal_lab(const char *mode) {
#if defined(__ANDROID__) || defined(OCN_ANDROID_SIGNALS_TEST)
    // Keep the shared desktop replay unchanged and match Android's default.
    if (!mode) return 1;
#endif
    return mode && (*mode=='C' || *mode=='E') && !mode[1];
}
