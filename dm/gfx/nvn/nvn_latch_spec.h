// Mapped-latch speculative encoding (DM_NVN_LATCH_SPEC, off by default): the rules apart from the queue and the
// replay, so dm/gfx/tests/t_latch_spec.c drives them on the host.
//
// The replay worker parks while every queue head waits on a mapped event word (nvn_queue.inc): in the
// 2027-01-02 1.9.15 log that park is 5-12 ms of a 26-35 ms frame, once a frame, the signal coming from a game
// thread that itself waited on a GPU fence. The continuation behind the latch is encoded only after it, so the
// GPU then waits for the encoding. With the switch on, a bounded slice of that continuation is encoded during
// the park and its chunk is held unsubmitted until the latch releases (gfx_vk.c dm_latch_spec_*): the submit
// order, the receipt and the fence stay exactly as without it, only the CPU work moves earlier.
//
// What it cannot keep: encoding reads guest memory (descriptor tables, uniform and vertex copies, texture
// uploads) that the producer may still write before it signals, where the wait's semantics promise those writes
// to the continuation. So the slice is small, ops with CPU-visible side effects are refused outright (below),
// and a slice starts only once the park has held with no new work queued (nvn_queue.inc) and the continuation
// is not tiny: the 1.9.16 log's only slice encoded a trivial continuation in a light scene (slice_ms=0.000),
// was forced out 1.148 ms later, and the old guard ended the experiment for the session before the heavy scene
// it exists for was ever measured. The guard now tells how a held slice ended (nq_spec_end): a soft end --
// other work or a present had to go first, an internal submit wait proceeded, the latch stayed shut far past
// the slice, the slice overran its budget -- counts toward a run that pauses the experiment for a cooldown
// and then retries; only a hard end, work actually submitted out of order or an external read or pool drop
// proceeding over the held chunk, disables it for the session. Guest writes landing during the park are
// counted and logged, not a trip: a game preparing its next frame writes guest memory then whether or not the
// slice read it, so the count says how exposed a run was, and the picture says whether it mattered. Off,
// nothing here runs.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "nvn_obj.h"

enum { NQ_SPEC_MAX_OPS = 8192 };   // ops scanned, and the most a slice may encode: the scan covers the slice
enum { NQ_SPEC_MIN_OPS = 64, NQ_SPEC_MIN_BYTES = 4096 };   // a whole continuation under both is not worth holding
#define NQ_SPEC_PARK_MIN_NS 1000000ull        // the park holds this long, no new work queued, before a slice
#define NQ_SPEC_LONG_NS 50000000ull           // held past this, the latch stayed shut far past the slice
#define NQ_SPEC_COOLDOWN_NS 1000000000ull     // a soft trip pauses slices this long, then retries

// DM_NVN_LATCH_SPEC=<ms>: 0 or unset off; 1..8 the slice's budget in ms (a bare 1 is the smallest slice, not
// "on at the default": the budget is the risk knob, so it is the value). Anything else is off.
static inline unsigned nq_spec_budget_ms(const char *v) {
    if (!v || !*v) return 0;
    char *end; long ms = strtol(v, &end, 10);
    if (end == v || *end) return 0;
    return ms < 1 ? 0 : ms > 8 ? 8 : (unsigned)ms;
}

// An op a slice may encode: no CPU-visible side effect, no scheduler action, no nested list (capture flattens
// those, so one here means the bytes are not what the scan thinks). Draws and dispatches stay: their GPU work
// runs only after the held chunk is submitted, past the latch. What they snapshot on the CPU is the named risk.
static inline int nq_spec_op_ok(uint32_t op) {
    switch (op) {
        case OP_SIGNAL_EVENT: case OP_REPORT_COUNTER: case OP_COPY_B2B: case OP_UPDATE_UB:
        case OP_COPY_B2T: case OP_COPY_T2B: case OP_COPY_T2T: case OP_RESET_COUNTER:
        case OP_CLEAR_TEX: case OP_CLEAR_BUF: case OP_RENDER_COND: case OP_FENCE_SYNC:
        case OP_WAIT_EVENT: case OP_WAIT_SYNC: case OP_JUMP: case OP_CALL: case OP_BEGIN:
        case OP_DLSS:
            return 0;
        default:
            return op < OP_COUNT_;
    }
}

// The first max_ops ops of a continuation: 1 when every one may be encoded speculatively and the walk stays
// inside the bytes. OP_END ends it cleanly (*ended, with the op and byte counts of the whole continuation);
// running out of ops is fine (the slice stops there too, and the continuation plainly is not tiny).
static inline int nq_spec_scan_ex(const uint8_t *p, size_t len, unsigned max_ops,
                                  unsigned *ops, size_t *bytes, int *ended) {
    size_t at = 0;
    *ops = 0; *bytes = 0; *ended = 0;
    for (unsigned i = 0; i < max_ops; i++) {
        if (len - at < sizeof(op_hdr)) return 0;
        op_hdr h; memcpy(&h, p + at, sizeof h);
        if (h.size < sizeof(op_hdr) || (h.size & 7) || h.size > len - at) return 0;
        if (h.op == OP_END) { *ops = i; *bytes = at; *ended = 1; return 1; }
        if (!nq_spec_op_ok(h.op)) return 0;
        at += h.size;
    }
    *ops = max_ops; *bytes = at;
    return 1;
}
static inline int nq_spec_scan(const uint8_t *p, size_t len, unsigned max_ops) {
    unsigned ops; size_t bytes; int ended;
    return nq_spec_scan_ex(p, len, max_ops, &ops, &bytes, &ended);
}
// A continuation worth a slice: it runs past the scan, or the whole of it is at least the minimum above. A
// trivial one encodes in no time after the latch anyway; holding its chunk only invites a forced end.
static inline int nq_spec_worth(unsigned ops, size_t bytes, int ended) {
    return !ended || ops >= NQ_SPEC_MIN_OPS || bytes >= NQ_SPEC_MIN_BYTES;
}

// How a held slice ended. The queue names other work and a present; the replay names the rest through
// dm_latch_spec_violated (gfx_vk.c), whose value is one of these. Soft ends say the park was not the quiet
// stretch the slice wants; hard ends say order was actually broken over the held chunk.
enum nq_spec_end {
    NQ_SPEC_END_CLEAN = 0,     // the latch released, or the slice's own node was reached in order
    NQ_SPEC_END_OTHER_WORK,    // soft: another commands node had to encode first
    NQ_SPEC_END_PRESENT,       // soft: a present had to go first
    NQ_SPEC_END_SUBMIT_WAIT,   // soft: an internal submit/all wait proceeded (its submit was suppressed)
    NQ_SPEC_END_COMMIT,        // hard: a commit submitted the held chunk before the latch released
    NQ_SPEC_END_EXTERNAL,      // hard: an external read or pool drop proceeded over the held chunk
};
static inline int nq_spec_end_hard(int end) {
    return end == NQ_SPEC_END_COMMIT || end == NQ_SPEC_END_EXTERNAL;
}
static inline const char *nq_spec_end_name(int end) {
    switch (end) {
        case NQ_SPEC_END_OTHER_WORK: return "other-work";
        case NQ_SPEC_END_PRESENT: return "present";
        case NQ_SPEC_END_SUBMIT_WAIT: return "submit-wait";
        case NQ_SPEC_END_COMMIT: return "commit";
        case NQ_SPEC_END_EXTERNAL: return "external-read";
        default: return "clean";
    }
}

// The session guard: counters the worker feeds once a slice, and the rule above. A clean slice resets the
// soft run; NQ_SPEC_SOFT_MAX soft ends in a row (a forced end, a long latch or a budget overrun, in any mix)
// pause slices for the cooldown and reset the run, so a scene where the park is never quiet is sampled again
// a second later instead of ending the test. The long and overrun totals are cumulative, never reset by the
// slice that follows: until 1.9.17 the overrun was noted as the slice ended and then cleared by that same
// slice's finish, so it could never accumulate. Guest writes during the park only count (above).
typedef struct {
    unsigned forced_other, forced_present, submit_waits, hard_commit, hard_external;
    unsigned guest_writes, clean, soft_run, soft_trips;
    unsigned long_run, overrun_run, long_total, overrun_total;
    uint64_t cooldown_until_ns;
    int off, hard_reason;
} nq_spec_guard;
enum { NQ_SPEC_SOFT_MAX = 3 };
static inline int nq_spec_guard_ready(const nq_spec_guard *g, uint64_t now_ns) {
    return !g->off && now_ns >= g->cooldown_until_ns;
}
// One slice's end. Returns 1 while the experiment may go on (a cooldown still counts as going on).
static inline int nq_spec_guard_note(nq_spec_guard *g, int end, int guest_wrote,
                                     int long_latch, int overran, uint64_t now_ns) {
    if (g->off) return 0;
    g->guest_writes += !!guest_wrote;
    switch (end) {
        case NQ_SPEC_END_OTHER_WORK: g->forced_other++; break;
        case NQ_SPEC_END_PRESENT: g->forced_present++; break;
        case NQ_SPEC_END_SUBMIT_WAIT: g->submit_waits++; break;
        case NQ_SPEC_END_COMMIT: g->hard_commit++; break;
        case NQ_SPEC_END_EXTERNAL: g->hard_external++; break;
        default: break;
    }
    g->long_run = long_latch ? g->long_run + 1 : 0;
    g->overrun_run = overran ? g->overrun_run + 1 : 0;
    g->long_total += !!long_latch;
    g->overrun_total += !!overran;
    if (nq_spec_end_hard(end)) { g->off = 1; g->hard_reason = end; return 0; }
    if (end == NQ_SPEC_END_CLEAN && !long_latch && !overran) {
        g->clean++; g->soft_run = 0;
        return 1;
    }
    if (++g->soft_run >= NQ_SPEC_SOFT_MAX) {
        g->soft_run = 0; g->long_run = 0; g->overrun_run = 0;
        g->soft_trips++;
        g->cooldown_until_ns = now_ns + NQ_SPEC_COOLDOWN_NS;
    }
    return 1;
}
