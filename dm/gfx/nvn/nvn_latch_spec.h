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
// proceeding over the held chunk, disables it for the session. 1.9.18: the tiny rule itself was right, but
// only the first mapped head's segment was ever judged, and that segment is the trivial one -- the large
// encoding work behind another head was never even evaluated, so slices stayed tiny or never started. The
// park is now timed as an episode (any head's continuation may be picked, the largest worth one is), a job
// queued behind a parked head does not restart the quiet timer (only work that actually becomes runnable
// does, nvn_queue.inc), and a continuation whose clean prefix before a refused op (a signal, an update, a
// copy: never encoded early) is itself worth a slice is sliced up to that op and resumed exactly there.
// Guest writes landing during the park are
// counted and logged, not a trip: a game preparing its next frame writes guest memory then whether or not the
// slice read it, so the count says how exposed a run was, and the picture says whether it mattered. Off,
// nothing here runs.
//
// 1.9.19: the 1.9.18 log (cap 40, FG off, NPU on) judged 11423 heads and sliced none: tiny=3836,
// refused=7587, prefix=0, and the largest candidate judged was 46 ops / 1296 bytes, under the tiny rule
// every time. The segment right behind a mapped head is structurally small -- capture cuts a submission at
// every wait and signal, so that segment is only the work between two synchronisation points -- and the
// frame's real encoding (about 37 packets and 1.3 MiB of commands a frame in that log) sits in later
// segments of the same job. Judging the first segment alone can therefore never slice, and lowering the
// tiny rule would only encode trivial work earlier for no saving. The candidate is now a chain: consecutive
// commands segments of the same job, in order, crossing only event-wait nodes between them (a wait encodes
// nothing; crossing it is the same speculation as the first latch, bounded by the same budget, quiet park,
// one slice a frame and guard). Nothing is skipped inside a segment: the chain stops before the first
// refused op (signal/update/copy and the rest, never encoded early, and never jumped over -- the clean work
// behind an update or copy reads what it writes, and behind a signal it would submit before the signal),
// before a fence node (its receipt must not publish over unsubmitted work), before a sync wait or a present,
// and at the job's end (the next job's receipt and frame are its own). The tiny rule judges the chain's
// total, so a slice is taken only when the chained encoding is actually worth moving. The held chunk is
// released clean only once every wait the chain crossed has been consumed in order and the final segment is
// reached; other work or a present forcing it out early is the same soft end as before. Why a chain stopped
// is counted by reason, so the next log says which boundary actually binds.
//
// 1.9.20: the 1.9.19 logs (cap 40, NPU on; FG off, then FG on) again sliced none: 7718 and 7625 heads
// judged, the largest candidate still 46 ops / 1296 bytes, and every chain stopped at its first
// segment -- signal (2561/2539), another refused op (2568/2539), or the job's end (2589/2547), with no
// multi-segment chain judged at all. Capture cuts at every wait and signal, so a signal or another
// refused op (report/reset counter, render condition, DLSS) sits inside the first segment, and the
// walk's one exact EVENT -> COMMANDS step never happened. The chain now crosses any run of
// consecutive event waits (EVENT -> EVENT -> COMMANDS included) and, on the same queue and frame,
// a job boundary into commands or event waits then commands, provided every job it leaves behind
// has a private receipt (refs == 1: no client can be waiting on it, so suppressing its publish
// until the final segment commits cannot stall a producer) and the boundary is not a present,
// fence or sync node. A crossed job's publish and retirement are deferred until that final commit
// (nvn_queue.inc), so its snapshots stay pinned while the held chunk is unsubmitted. Refused ops
// are still never encoded early or jumped over, and the guards are unchanged. The log now splits
// the job-end stop by what actually bound it, names the refused op, and records how much work sat
// behind that op and in the next job, so the next run says whether any of this binds.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "nvn_obj.h"

enum { NQ_SPEC_MAX_OPS = 8192 };   // ops scanned, and the most a slice may encode: the scan covers the slice
enum { NQ_SPEC_MAX_SEGS = 8 };     // commands segments one chain may span (1.9.19, above)
enum { NQ_SPEC_MAX_WAITS = 32 };   // event waits one chain may cross, consecutive runs included (1.9.20)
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

// A continuation worth a slice: it runs past the scan, or the whole of it is at least the minimum above. A
// trivial one encodes in no time after the latch anyway; holding its chunk only invites a forced end.
static inline int nq_spec_worth(unsigned ops, size_t bytes, int ended) {
    return !ended || ops >= NQ_SPEC_MIN_OPS || bytes >= NQ_SPEC_MIN_BYTES;
}

// The first max_ops ops of a continuation: 1 when a slice may encode from its start and the walk stays
// inside the bytes. OP_END ends it cleanly (*ended, with the op and byte counts of the whole continuation);
// running out of ops is fine (the slice stops there too, and the continuation plainly is not tiny). A
// refused op (a signal, an update, a copy: never encoded early) stops the scan at *prefix: the slice is
// capped at the prefix's op count, so it resumes exactly at the refused op once the latch is reached in
// order, and the prefix is worth slicing only by the same tiny rule. A refused op behind a trivial prefix
// refuses the whole continuation, as before. *ops/*bytes always name the clean prefix scanned, so the
// caller can tell a tiny prefix from broken bytes only by the return: broken bytes return 0 with the
// counts of whatever clean prefix preceded them.
static inline int nq_spec_scan_prefix_ex(const uint8_t *p, size_t len, unsigned max_ops,
                                         unsigned *ops, size_t *bytes, int *ended, int *prefix) {
    size_t at = 0;
    *ops = 0; *bytes = 0; *ended = 0; *prefix = 0;
    for (unsigned i = 0; i < max_ops; i++) {
        if (len - at < sizeof(op_hdr)) { *ops = i; *bytes = at; return 0; }
        op_hdr h; memcpy(&h, p + at, sizeof h);
        if (h.size < sizeof(op_hdr) || (h.size & 7) || h.size > len - at) { *ops = i; *bytes = at; return 0; }
        if (h.op == OP_END) { *ops = i; *bytes = at; *ended = 1; return 1; }
        if (!nq_spec_op_ok(h.op)) {
            *ops = i; *bytes = at;
            if (!nq_spec_worth(i, at, 1)) return 0;
            *prefix = 1;
            return 1;
        }
        at += h.size;
    }
    *ops = max_ops; *bytes = at;
    return 1;
}
static inline int nq_spec_scan_ex(const uint8_t *p, size_t len, unsigned max_ops,
                                  unsigned *ops, size_t *bytes, int *ended) {
    int prefix;
    return nq_spec_scan_prefix_ex(p, len, max_ops, ops, bytes, ended, &prefix) && !prefix;
}
static inline int nq_spec_scan(const uint8_t *p, size_t len, unsigned max_ops) {
    unsigned ops; size_t bytes; int ended;
    return nq_spec_scan_ex(p, len, max_ops, &ops, &bytes, &ended);
}

// One segment's clean run, for the chain (1.9.19): the ops a slice may encode from its start, up to
// max_ops. Unlike the prefix scan above, a refused op does not refuse the segment -- it stops the run
// there and names itself in *refused (the op, or -1), so the caller can add the run to the chain's total
// and judge the total, and count which op actually binds. *ended: OP_END reached inside the run (the whole
// segment is clean). Running out of max_ops stops cleanly with neither flag: the segment runs past the
// slice. Broken bytes return 0 with the clean run before them counted, as the prefix scan does.
static inline int nq_spec_scan_run(const uint8_t *p, size_t len, unsigned max_ops,
                                   unsigned *ops, size_t *bytes, int *ended, int *refused) {
    size_t at = 0;
    *ops = 0; *bytes = 0; *ended = 0; *refused = -1;
    for (unsigned i = 0; i < max_ops; i++) {
        if (len - at < sizeof(op_hdr)) { *ops = i; *bytes = at; return 0; }
        op_hdr h; memcpy(&h, p + at, sizeof h);
        if (h.size < sizeof(op_hdr) || (h.size & 7) || h.size > len - at) { *ops = i; *bytes = at; return 0; }
        if (h.op == OP_END) { *ops = i; *bytes = at; *ended = 1; return 1; }
        if (!nq_spec_op_ok(h.op)) { *ops = i; *bytes = at; *refused = (int)h.op; return 1; }
        at += h.size;
    }
    *ops = max_ops; *bytes = at;
    return 1;
}
// Why a chain stopped, counted in the log so the next run names the binding boundary. The queue fills
// these in as it walks a job's nodes; the refused classes split the ops a slice must never encode early
// or jump over (a signal's post, an update's CPU write, a copy's or clear's transfer).
enum nq_spec_stop {
    NQ_SPEC_STOP_JOB_END = 0,   // the job ended: the next job is not the chain's to take
    NQ_SPEC_STOP_SIGNAL,        // a signal op: never encoded early, never jumped over
    NQ_SPEC_STOP_UPDATE,        // a uniform update: a CPU write the work behind it reads
    NQ_SPEC_STOP_COPY,          // a copy or clear: a transfer the work behind it may read
    NQ_SPEC_STOP_OTHER_OP,      // another refused op (report, render condition, fence sync, ...)
    NQ_SPEC_STOP_BROKEN,        // bytes the scan cannot walk
    NQ_SPEC_STOP_FENCE,         // a fence node: its receipt must not publish over held work
    NQ_SPEC_STOP_SYNC,          // a sync wait node: another receipt's order, not crossed
    NQ_SPEC_STOP_CAP,           // the slice's op cap: the chain runs past it, plainly worth it
    NQ_SPEC_STOP_SEGS,          // the segment cap
    NQ_SPEC_STOP_COUNT
};
static inline int nq_spec_stop_of_op(int op) {
    switch (op) {
        case OP_SIGNAL_EVENT: return NQ_SPEC_STOP_SIGNAL;
        case OP_UPDATE_UB: return NQ_SPEC_STOP_UPDATE;
        case OP_COPY_B2B: case OP_COPY_B2T: case OP_COPY_T2B: case OP_COPY_T2T:
        case OP_CLEAR_TEX: case OP_CLEAR_BUF: return NQ_SPEC_STOP_COPY;
        default: return NQ_SPEC_STOP_OTHER_OP;
    }
}
// The refused op itself, counted apart from its stop class (1.9.20): the 1.9.19 log's other_op
// bucket could not say whether a report, a render condition or DLSS bound the chain, and each has a
// different answer. Signal/update/copy keep their stop classes; these split the rest.
enum nq_spec_refused {
    NQ_SPEC_REFUSED_SIGNAL = 0,
    NQ_SPEC_REFUSED_UPDATE,
    NQ_SPEC_REFUSED_COPY,
    NQ_SPEC_REFUSED_CLEAR,
    NQ_SPEC_REFUSED_REPORT,
    NQ_SPEC_REFUSED_RESET,
    NQ_SPEC_REFUSED_RENDER_COND,
    NQ_SPEC_REFUSED_DLSS,
    NQ_SPEC_REFUSED_FENCE_SYNC,
    NQ_SPEC_REFUSED_WAIT,
    NQ_SPEC_REFUSED_NESTED,
    NQ_SPEC_REFUSED_OTHER,
    NQ_SPEC_REFUSED_COUNT
};
static inline int nq_spec_refused_of_op(int op) {
    switch (op) {
        case OP_SIGNAL_EVENT: return NQ_SPEC_REFUSED_SIGNAL;
        case OP_UPDATE_UB: return NQ_SPEC_REFUSED_UPDATE;
        case OP_COPY_B2B: case OP_COPY_B2T: case OP_COPY_T2B: case OP_COPY_T2T:
            return NQ_SPEC_REFUSED_COPY;
        case OP_CLEAR_TEX: case OP_CLEAR_BUF: return NQ_SPEC_REFUSED_CLEAR;
        case OP_REPORT_COUNTER: return NQ_SPEC_REFUSED_REPORT;
        case OP_RESET_COUNTER: return NQ_SPEC_REFUSED_RESET;
        case OP_RENDER_COND: return NQ_SPEC_REFUSED_RENDER_COND;
        case OP_DLSS: return NQ_SPEC_REFUSED_DLSS;
        case OP_FENCE_SYNC: return NQ_SPEC_REFUSED_FENCE_SYNC;
        case OP_WAIT_EVENT: case OP_WAIT_SYNC: return NQ_SPEC_REFUSED_WAIT;
        case OP_JUMP: case OP_CALL: case OP_BEGIN: return NQ_SPEC_REFUSED_NESTED;
        default: return NQ_SPEC_REFUSED_OTHER;
    }
}
// What sat behind a refused op in its segment (1.9.20, counted, never encoded): the ops and bytes
// from just past the refused op at byte offset `at` to the segment's OP_END, a broken record, or
// the op cap. It says how much work jumping the op would unlock, which the chain must not do.
static inline void nq_spec_scan_rest(const uint8_t *p, size_t len, size_t at, unsigned max_ops,
                                     unsigned *ops, size_t *bytes) {
    *ops = 0; *bytes = 0;
    for (unsigned i = 0; i < max_ops; i++) {
        if (len - at < sizeof(op_hdr)) return;
        op_hdr h; memcpy(&h, p + at, sizeof h);
        if (h.size < sizeof(op_hdr) || (h.size & 7) || h.size > len - at) return;
        if (h.op == OP_END) return;
        at += h.size; *ops = i + 1; *bytes += h.size;
    }
}
// A chain worth a slice: the same tiny rule, on the chain's total. A chain that ran to the op cap is
// worth whatever it stopped at; one that stopped at a boundary or a refused op is worth only by size, so
// chaining trivial segments never manufactures a slice.
static inline int nq_spec_chain_worth(unsigned ops, size_t bytes, int stop) {
    return stop == NQ_SPEC_STOP_CAP || nq_spec_worth(ops, bytes, 1);
}

// Which of two worth continuations a slice takes: the larger encoding job, ops first (they drive the
// encode time) and bytes to break a tie. The first head's segment is the trivial one in the logs, so
// taking it by position starved the slice; every mapped head is judged and this picks among them.
static inline int nq_spec_bigger(unsigned ops, size_t bytes, unsigned best_ops, size_t best_bytes) {
    return ops > best_ops || (ops == best_ops && bytes > best_bytes);
}

// The park episode's quiet timer: a slice starts only once every head has stayed parked on a mapped word
// for NQ_SPEC_PARK_MIN_NS with no new runnable work queued. The episode, not one candidate, is timed, so
// the candidate set may be re-judged whole when the timer matures; runnable work arriving (enqueues, the
// caller's count of jobs that actually became runnable) or the park ending restarts it. Returns 1 when a
// slice may be judged now.
typedef struct { uint64_t since_ns, enqueues; int active; } nq_spec_park;
static inline int nq_spec_park_ready(nq_spec_park *p, int eligible, uint64_t enqueues, uint64_t now_ns) {
    if (!eligible) { p->active = 0; return 0; }
    if (!p->active || p->enqueues != enqueues) {
        p->active = 1; p->enqueues = enqueues; p->since_ns = now_ns;
        return 0;
    }
    return now_ns - p->since_ns >= NQ_SPEC_PARK_MIN_NS;
}
static inline void nq_spec_park_reset(nq_spec_park *p) { p->active = 0; }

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
