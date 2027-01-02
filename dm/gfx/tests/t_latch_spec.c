// dm/gfx/nvn/nvn_latch_spec.h: DM_NVN_LATCH_SPEC's budget, which ops a speculative slice may encode, the scan
// over a continuation's bytes, the tiny-continuation rule, and the guard: soft ends cool down and retry, hard ends disable it.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../nvn/nvn_latch_spec.h"

static size_t put(uint8_t *p, uint32_t op, uint32_t size) {
    op_hdr h = {op, size};
    memcpy(p, &h, sizeof h);
    memset(p + sizeof h, 0, size - sizeof h);
    return size;
}

int main(void) {
    // The budget: off unless a plain 1..8, clamped at the top
    assert(nq_spec_budget_ms(NULL) == 0);
    assert(nq_spec_budget_ms("") == 0);
    assert(nq_spec_budget_ms("0") == 0);
    assert(nq_spec_budget_ms("-3") == 0);
    assert(nq_spec_budget_ms("on") == 0);
    assert(nq_spec_budget_ms("3ms") == 0);
    assert(nq_spec_budget_ms("1") == 1);
    assert(nq_spec_budget_ms("3") == 3);
    assert(nq_spec_budget_ms("8") == 8);
    assert(nq_spec_budget_ms("40") == 8);

    // Side effects and scheduler actions are refused; draws, binds and state pass
    assert(!nq_spec_op_ok(OP_UPDATE_UB));
    assert(!nq_spec_op_ok(OP_COPY_B2B));
    assert(!nq_spec_op_ok(OP_SIGNAL_EVENT));
    assert(!nq_spec_op_ok(OP_FENCE_SYNC));
    assert(!nq_spec_op_ok(OP_REPORT_COUNTER));
    assert(!nq_spec_op_ok(OP_RENDER_COND));
    assert(!nq_spec_op_ok(OP_WAIT_EVENT));
    assert(!nq_spec_op_ok(OP_CALL));
    assert(!nq_spec_op_ok(OP_COUNT_));
    assert(nq_spec_op_ok(OP_DRAW));
    assert(nq_spec_op_ok(OP_DRAW_IDX));
    assert(nq_spec_op_ok(OP_DISPATCH));
    assert(nq_spec_op_ok(OP_BIND_PROGRAM));
    assert(nq_spec_op_ok(OP_SET_RT));
    assert(nq_spec_op_ok(OP_CLEAR_COLOR));
    assert(nq_spec_op_ok(OP_BARRIER));

    // The scan: a clean continuation, one with a refused op inside the slice, one past it, and broken bytes
    uint8_t buf[256];
    size_t n = 0;
    n += put(buf + n, OP_BIND_PROGRAM, 16);
    n += put(buf + n, OP_DRAW, 40);
    n += put(buf + n, OP_END, 8);
    assert(nq_spec_scan(buf, n, NQ_SPEC_MAX_OPS));
    assert(nq_spec_scan(buf, n, 2));            // the slice stops before the end: still fine
    assert(!nq_spec_scan(buf, n - 8, NQ_SPEC_MAX_OPS));   // no END inside the bytes
    assert(!nq_spec_scan(buf, 4, NQ_SPEC_MAX_OPS));
    size_t m = 0;
    m += put(buf + m, OP_DRAW, 40);
    m += put(buf + m, OP_UPDATE_UB, 24);
    m += put(buf + m, OP_END, 8);
    assert(!nq_spec_scan(buf, m, NQ_SPEC_MAX_OPS));
    assert(nq_spec_scan(buf, m, 1));            // refused op past the slice's op cap: not encoded
    m = 0;
    m += put(buf + m, OP_DRAW, 12);             // not a multiple of 8
    m += put(buf + m, OP_END, 8);
    assert(!nq_spec_scan(buf, m, NQ_SPEC_MAX_OPS));
    { op_hdr h = {OP_DRAW, 4096};               // past the bytes
      memcpy(buf, &h, sizeof h);
      assert(!nq_spec_scan(buf, sizeof h, NQ_SPEC_MAX_OPS)); }

    // The scan's counts and the tiny rule: the 1.9.16 slice was a trivial continuation (slice_ms=0.000)
    unsigned ops; size_t bytes; int ended;
    n = 0;
    n += put(buf + n, OP_BIND_PROGRAM, 16);
    n += put(buf + n, OP_DRAW, 40);
    n += put(buf + n, OP_END, 8);
    assert(nq_spec_scan_ex(buf, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended));
    assert(ended && ops == 2 && bytes == 56 && !nq_spec_worth(ops, bytes, ended));
    assert(nq_spec_scan_ex(buf, n, 2, &ops, &bytes, &ended));
    assert(!ended && ops == 2 && nq_spec_worth(ops, bytes, ended));   // runs past the scan: not tiny
    assert(nq_spec_worth(NQ_SPEC_MIN_OPS, 0, 1) && nq_spec_worth(0, NQ_SPEC_MIN_BYTES, 1));
    assert(!nq_spec_worth(NQ_SPEC_MIN_OPS - 1, NQ_SPEC_MIN_BYTES - 1, 1));

    // The prefix scan (1.9.18): a clean prefix worth a slice before a refused op is sliced up to that
    // op; the refused op itself (signal, update, copy) is never inside the slice. A trivial prefix
    // refuses the whole continuation, as before.
    static uint8_t big[8192];
    int prefix;
    for (int refused_op = 0; refused_op < 3; refused_op++) {
        uint32_t op = (uint32_t[]){OP_SIGNAL_EVENT, OP_UPDATE_UB, OP_COPY_B2B}[refused_op];
        n = 0;
        for (int i = 0; i < NQ_SPEC_MIN_OPS; i++) n += put(big + n, OP_BARRIER, 16);
        size_t at_refused = n;
        n += put(big + n, op, 24);
        n += put(big + n, OP_DRAW, 40);
        n += put(big + n, OP_END, 8);
        assert(nq_spec_scan_prefix_ex(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &prefix));
        assert(prefix && !ended && ops == NQ_SPEC_MIN_OPS && bytes == at_refused);
        assert(!nq_spec_scan(big, n, NQ_SPEC_MAX_OPS));   // the old whole scan still refuses it
    }
    n = 0;   // worth by bytes alone: two large clean ops, then a copy
    n += put(big + n, OP_DRAW, 2048);
    n += put(big + n, OP_DRAW, 2048);
    n += put(big + n, OP_COPY_T2T, 24);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_prefix_ex(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &prefix));
    assert(prefix && ops == 2 && bytes == 4096);
    n = 0;   // a trivial prefix before a refused op: refused whole
    n += put(big + n, OP_BIND_PROGRAM, 16);
    n += put(big + n, OP_UPDATE_UB, 24);
    n += put(big + n, OP_END, 8);
    assert(!nq_spec_scan_prefix_ex(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &prefix));
    assert(!prefix && ops == 1 && bytes == 16);
    n = 0;   // no refused op: not a prefix, ended as before
    n += put(big + n, OP_DRAW, 40);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_prefix_ex(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &prefix));
    assert(!prefix && ended && ops == 1);
    // The chain's segment scan (1.9.19): a refused op stops the run and names itself instead of
    // refusing the segment, so the chain's total can be judged; the tiny rule then judges that total,
    // and chaining trivial segments never manufactures a slice
    int refused;
    n = 0;   // a tiny segment ending at a signal: the 1.9.18 log's shape (46 ops at most)
    for (int i = 0; i < 46; i++) n += put(big + n, OP_BARRIER, 16);
    n += put(big + n, OP_SIGNAL_EVENT, 24);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_run(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused));
    assert(ops == 46 && !ended && refused == OP_SIGNAL_EVENT);
    assert(nq_spec_stop_of_op(refused) == NQ_SPEC_STOP_SIGNAL);
    assert(!nq_spec_chain_worth(ops, bytes, NQ_SPEC_STOP_SIGNAL));
    n = 0;   // an update and a copy stop the run the same way, by their own reasons
    n += put(big + n, OP_DRAW, 40);
    n += put(big + n, OP_UPDATE_UB, 24);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_run(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused));
    assert(ops == 1 && refused == OP_UPDATE_UB && nq_spec_stop_of_op(refused) == NQ_SPEC_STOP_UPDATE);
    n = 0;
    n += put(big + n, OP_COPY_T2B, 24);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_run(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused));
    assert(ops == 0 && nq_spec_stop_of_op(refused) == NQ_SPEC_STOP_COPY);
    assert(nq_spec_stop_of_op(OP_REPORT_COUNTER) == NQ_SPEC_STOP_OTHER_OP);
    n = 0;   // a whole clean segment: ended, nothing refused, the chain may cross the next wait
    for (int i = 0; i < 46; i++) n += put(big + n, OP_BARRIER, 16);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_run(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused));
    assert(ops == 46 && ended && refused == -1);
    // That segment chained with a large one across a wait is worth a slice by its total; two tiny
    // segments chained are not, and a chain that ran to the op cap is worth whatever it stopped at
    assert(nq_spec_chain_worth(46 + 200, 46 * 16 + 200 * 16, NQ_SPEC_STOP_SIGNAL));
    assert(!nq_spec_chain_worth(46 + 10, 46 * 16 + 10 * 16, NQ_SPEC_STOP_JOB_END));
    assert(!nq_spec_chain_worth(46 + 10, 46 * 16 + 10 * 16, NQ_SPEC_STOP_FENCE));
    assert(nq_spec_chain_worth(NQ_SPEC_MAX_OPS, 0, NQ_SPEC_STOP_CAP));
    assert(nq_spec_chain_worth(2, NQ_SPEC_MIN_BYTES, NQ_SPEC_STOP_SYNC));
    n = 0;   // broken bytes: no run past them, the clean prefix counted
    n += put(big + n, OP_BARRIER, 16);
    { op_hdr h = {OP_DRAW, 4096}; memcpy(big + n, &h, sizeof h); n += sizeof h; }
    assert(!nq_spec_scan_run(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused));
    assert(ops == 1 && refused == -1);
    // The refused op itself, split from its stop class (1.9.20), and the work behind it counted
    assert(nq_spec_refused_of_op(OP_SIGNAL_EVENT) == NQ_SPEC_REFUSED_SIGNAL);
    assert(nq_spec_refused_of_op(OP_UPDATE_UB) == NQ_SPEC_REFUSED_UPDATE);
    assert(nq_spec_refused_of_op(OP_COPY_B2T) == NQ_SPEC_REFUSED_COPY);
    assert(nq_spec_refused_of_op(OP_CLEAR_TEX) == NQ_SPEC_REFUSED_CLEAR);
    assert(nq_spec_refused_of_op(OP_REPORT_COUNTER) == NQ_SPEC_REFUSED_REPORT);
    assert(nq_spec_refused_of_op(OP_RESET_COUNTER) == NQ_SPEC_REFUSED_RESET);
    assert(nq_spec_refused_of_op(OP_RENDER_COND) == NQ_SPEC_REFUSED_RENDER_COND);
    assert(nq_spec_refused_of_op(OP_DLSS) == NQ_SPEC_REFUSED_DLSS);
    assert(nq_spec_refused_of_op(OP_FENCE_SYNC) == NQ_SPEC_REFUSED_FENCE_SYNC);
    assert(nq_spec_refused_of_op(OP_WAIT_SYNC) == NQ_SPEC_REFUSED_WAIT);
    assert(nq_spec_refused_of_op(OP_CALL) == NQ_SPEC_REFUSED_NESTED);
    n = 0;
    n += put(big + n, OP_BARRIER, 16);
    size_t at_refused2 = n;
    n += put(big + n, OP_RENDER_COND, 24);
    n += put(big + n, OP_DRAW, 40);
    n += put(big + n, OP_BARRIER, 16);
    n += put(big + n, OP_END, 8);
    assert(nq_spec_scan_run(big, n, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused));
    assert(ops == 1 && refused == OP_RENDER_COND);
    unsigned rest_ops; size_t rest_bytes;
    nq_spec_scan_rest(big, n, at_refused2 + 24, NQ_SPEC_MAX_OPS, &rest_ops, &rest_bytes);
    assert(rest_ops == 2 && rest_bytes == 56);
    nq_spec_scan_rest(big, n, n, NQ_SPEC_MAX_OPS, &rest_ops, &rest_bytes);   // nothing behind the end
    assert(rest_ops == 0 && rest_bytes == 0);
    // The largest worth candidate wins, ops first, bytes on a tie (the first head is the trivial one)
    assert(nq_spec_bigger(200, 1000, 2, 56));
    assert(!nq_spec_bigger(2, 56, 200, 1000));
    assert(nq_spec_bigger(64, 8192, 64, 4096) && !nq_spec_bigger(64, 4096, 64, 4096));
    // The park episode timer: matures after the quiet minimum, runnable work or the park ending
    // restarts it, and the candidate set changing alone does not
    nq_spec_park park = {0};
    const uint64_t p0 = 5000000000ull;
    assert(!nq_spec_park_ready(&park, 1, 7, p0));
    assert(!nq_spec_park_ready(&park, 1, 7, p0 + NQ_SPEC_PARK_MIN_NS - 1));
    assert(nq_spec_park_ready(&park, 1, 7, p0 + NQ_SPEC_PARK_MIN_NS));
    assert(!nq_spec_park_ready(&park, 1, 8, p0 + NQ_SPEC_PARK_MIN_NS));   // runnable work queued
    assert(!nq_spec_park_ready(&park, 1, 8, p0 + 2 * NQ_SPEC_PARK_MIN_NS - 1));
    assert(nq_spec_park_ready(&park, 1, 8, p0 + 2 * NQ_SPEC_PARK_MIN_NS));
    assert(!nq_spec_park_ready(&park, 0, 8, p0 + 3 * NQ_SPEC_PARK_MIN_NS));   // the park ended
    assert(!nq_spec_park_ready(&park, 1, 8, p0 + 3 * NQ_SPEC_PARK_MIN_NS));
    assert(nq_spec_park_ready(&park, 1, 8, p0 + 4 * NQ_SPEC_PARK_MIN_NS));

    // The guard: a soft end counts by its reason and never ends the session; a run of them cools down
    const uint64_t t0 = 1000000000ull;
    nq_spec_guard g = {0};
    assert(nq_spec_guard_ready(&g, t0));
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_CLEAN, 0, 0, 0, t0) && g.clean == 1);
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_OTHER_WORK, 1, 0, 0, t0) && !g.off);
    assert(g.forced_other == 1 && g.guest_writes == 1 && g.soft_run == 1);
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_CLEAN, 0, 0, 0, t0) && g.soft_run == 0);
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_PRESENT, 0, 0, 0, t0) && g.forced_present == 1);
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_SUBMIT_WAIT, 0, 0, 0, t0) && g.submit_waits == 1);
    assert(nq_spec_guard_ready(&g, t0));                       // two soft ends: still sampling
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_OTHER_WORK, 0, 0, 0, t0) && !g.off);
    assert(g.soft_trips == 1 && g.soft_run == 0);
    assert(!nq_spec_guard_ready(&g, t0 + NQ_SPEC_COOLDOWN_NS - 1));
    assert(nq_spec_guard_ready(&g, t0 + NQ_SPEC_COOLDOWN_NS));   // the cooldown over: it retries
    // Long latches and overruns are soft too, and their totals survive the clean slice after them
    g = (nq_spec_guard){0};
    for (int i = 0; i < NQ_SPEC_SOFT_MAX; i++)
        assert(nq_spec_guard_note(&g, NQ_SPEC_END_CLEAN, 0, 1, 1, t0));
    assert(!g.off && g.soft_trips == 1 && g.long_total == 3 && g.overrun_total == 3);
    assert(nq_spec_guard_note(&g, NQ_SPEC_END_CLEAN, 0, 0, 0, t0));
    assert(g.long_total == 3 && g.overrun_total == 3 && g.long_run == 0 && g.overrun_run == 0);
    for (int i = 0; i < 64; i++)                    // guest writes count, they do not trip the guard
        assert(nq_spec_guard_note(&g, NQ_SPEC_END_CLEAN, 1, 0, 0, t0));
    assert(g.guest_writes == 64 && !g.off && g.soft_trips == 1);
    // A hard end -- order actually broken over the held chunk -- ends it for the session, by reason
    g = (nq_spec_guard){0};
    assert(!nq_spec_guard_note(&g, NQ_SPEC_END_COMMIT, 0, 0, 0, t0) && g.off);
    assert(g.hard_commit == 1 && g.hard_reason == NQ_SPEC_END_COMMIT);
    assert(!nq_spec_guard_ready(&g, t0 + 10 * NQ_SPEC_COOLDOWN_NS));
    assert(!nq_spec_guard_note(&g, NQ_SPEC_END_CLEAN, 0, 0, 0, t0));   // stays off
    g = (nq_spec_guard){0};
    assert(!nq_spec_guard_note(&g, NQ_SPEC_END_EXTERNAL, 0, 0, 0, t0) && g.off);
    assert(g.hard_external == 1 && g.hard_reason == NQ_SPEC_END_EXTERNAL);
    assert(nq_spec_end_hard(NQ_SPEC_END_COMMIT) && nq_spec_end_hard(NQ_SPEC_END_EXTERNAL));
    assert(!nq_spec_end_hard(NQ_SPEC_END_OTHER_WORK) && !nq_spec_end_hard(NQ_SPEC_END_PRESENT)
        && !nq_spec_end_hard(NQ_SPEC_END_SUBMIT_WAIT) && !nq_spec_end_hard(NQ_SPEC_END_CLEAN));

    puts("t_latch_spec ok");
    return 0;
}
