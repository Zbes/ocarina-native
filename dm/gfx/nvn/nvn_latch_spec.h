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
// and the experiment disables itself for the session when its guards trip (nq_spec_guard): a forced submit or
// CPU read while a chunk is held, a latch that stays shut far past the slice, or slices that overrun their
// budget. Guest writes landing during the park are counted and logged, not a trip: a game preparing its next
// frame writes guest memory then whether or not the slice read it, so the count says how exposed a run was,
// and the picture says whether it mattered. Off, nothing here runs.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "nvn_obj.h"

enum { NQ_SPEC_MAX_OPS = 8192 };   // ops scanned, and the most a slice may encode: the scan covers the slice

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
// inside the bytes. OP_END ends it cleanly; running out of ops is fine (the slice stops there too).
static inline int nq_spec_scan(const uint8_t *p, size_t len, unsigned max_ops) {
    size_t at = 0;
    for (unsigned i = 0; i < max_ops; i++) {
        if (len - at < sizeof(op_hdr)) return 0;
        op_hdr h; memcpy(&h, p + at, sizeof h);
        if (h.size < sizeof(op_hdr) || (h.size & 7) || h.size > len - at) return 0;
        if (h.op == OP_END) return 1;
        if (!nq_spec_op_ok(h.op)) return 0;
        at += h.size;
    }
    return 1;
}

// The session guard: counters the worker feeds, and the rule that turns the experiment off for good. A forced
// submit while held breaks the order the hold exists to keep, so one is enough; the softer signs (a long
// latch, a budget overrun) need a run of them, so one odd frame does not end a test. Guest writes during the
// park only count (above).
typedef struct {
    unsigned forced, guest_writes, long_latches, overruns, clean;
    int off;
} nq_spec_guard;
enum { NQ_SPEC_LONG_MAX = 4, NQ_SPEC_OVERRUN_MAX = 4 };
static inline int nq_spec_guard_note(nq_spec_guard *g, int forced, int guest_wrote, int long_latch, int overran) {
    if (g->off) return 0;
    g->forced += !!forced;
    g->guest_writes += !!guest_wrote;
    g->long_latches = long_latch ? g->long_latches + 1 : 0;
    g->overruns = overran ? g->overruns + 1 : 0;
    if (!forced && !long_latch && !overran) g->clean++;
    if (g->forced || g->long_latches >= NQ_SPEC_LONG_MAX || g->overruns >= NQ_SPEC_OVERRUN_MAX)
        g->off = 1;
    return !g->off;
}
