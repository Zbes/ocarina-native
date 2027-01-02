// dm/gfx/nvn/nvn_latch_spec.h: DM_NVN_LATCH_SPEC's budget, which ops a speculative slice may encode, the scan
// over a continuation's bytes, and the guard that disables the experiment for the session.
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

    // The guard: one forced submit ends it; the soft signs need a run, and a clean slice resets the run
    nq_spec_guard g = {0};
    assert(nq_spec_guard_note(&g, 0, 0, 0, 0) && g.clean == 1);
    assert(!nq_spec_guard_note(&g, 1, 0, 0, 0) && g.off);
    assert(!nq_spec_guard_note(&g, 0, 0, 0, 0));   // stays off
    g = (nq_spec_guard){0};
    for (int i = 0; i < 64; i++)                    // guest writes count, they do not trip the guard
        assert(nq_spec_guard_note(&g, 0, 1, 0, 0));
    assert(g.guest_writes == 64 && !g.off);
    g = (nq_spec_guard){0};
    for (int i = 0; i < NQ_SPEC_LONG_MAX - 1; i++)
        assert(nq_spec_guard_note(&g, 0, 0, 1, 0));
    assert(!nq_spec_guard_note(&g, 0, 0, 1, 0) && g.off);
    g = (nq_spec_guard){0};
    for (int i = 0; i < NQ_SPEC_OVERRUN_MAX - 1; i++)
        assert(nq_spec_guard_note(&g, 0, 0, 0, 1));
    assert(!nq_spec_guard_note(&g, 0, 0, 0, 1) && g.off);

    puts("t_latch_spec ok");
    return 0;
}
