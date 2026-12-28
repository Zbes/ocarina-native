// Host + ARM64. Model only the live fields used by replay_ops.h.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { OP_BIND_STATE, OP_BIND_VATTR, OP_BIND_VSTREAM, OP_BIND_VBUF };
typedef struct { uint64_t target : 3, mask : 61; } blend_st;
typedef struct { uint32_t stride, divisor; } vs_st;
typedef struct { int32_t kind; uint8_t bytes[24]; } p_bind_state;
typedef struct { int32_t first, n; uint32_t st[32]; } p_bind_vattr;
typedef struct { int32_t first, n; vs_st st[16]; } p_bind_vstream;
static int g_d_init;
static struct {
    blend_st blend[8];
    uint32_t color, chmask, ms, poly, ds, attr[16];
    int nattr, nstream;
    vs_st stream[16];
} D;
static uint64_t now;
static int reads;
static uint64_t replay_clock_ns(void) { ++reads; return now; }
#include "../replay_ops.h"

static void test_state(void) {
    p_bind_state b = {0};
    assert(!replay_state_matches(OP_BIND_STATE, &b));
    g_d_init = 1;
    blend_st bs = { 7, 0xabc };
    memcpy(b.bytes, &bs, sizeof bs);
    D.blend[0] = bs;
    assert(!replay_state_matches(OP_BIND_STATE, &b));
    D.blend[7] = bs;
    assert(replay_state_matches(OP_BIND_STATE, &b));
    D.blend[7].mask ^= 1;   // same packet after an intervening state change
    assert(!replay_state_matches(OP_BIND_STATE, &b));
    uint32_t *fields[] = { &D.color, &D.chmask, &D.ms, &D.poly, &D.ds };
    for (int i = 0; i < 5; ++i) {
        b.kind = i + 1;
        *fields[i] = (uint32_t)(41 + i);
        memcpy(b.bytes, fields[i], sizeof *fields[i]);
        assert(replay_state_matches(OP_BIND_STATE, &b));
        b.bytes[3] ^= 1;
        assert(!replay_state_matches(OP_BIND_STATE, &b));
    }
    b.kind = 6;
    assert(!replay_state_matches(OP_BIND_STATE, &b));
    assert(!replay_state_matches(OP_BIND_VBUF, &b));

    p_bind_vattr a = { .n = 2, .st = {11, 22} };
    assert(!replay_state_matches(OP_BIND_VATTR, &a));
    D.nattr = 2;
    memcpy(D.attr, a.st, 2 * sizeof a.st[0]);
    assert(replay_state_matches(OP_BIND_VATTR, &a));
    a.n = 1;
    assert(!replay_state_matches(OP_BIND_VATTR, &a));
    a.n = D.nattr = -1;
    assert(!replay_state_matches(OP_BIND_VATTR, &a));
    p_bind_vstream v = { .n = 16 };
    D.nstream = 16;
    assert(replay_state_matches(OP_BIND_VSTREAM, &v));
    v.st[15].divisor = 3;
    assert(!replay_state_matches(OP_BIND_VSTREAM, &v));
    v.n = D.nstream = 17;
    assert(!replay_state_matches(OP_BIND_VSTREAM, &v));
}

static void test_phases(void) {
    replay_totals t = { .packets = 1 }, sum = {0};
    replay_walk w = { &t, replay_clock_ns(), RP_SETUP, 1 };
    now = 5;
    for (int i = 0; i < 10000; ++i) replay_work(&w, RP_GRAPHICS);
    assert(reads == 2);
    now = 50;
    replay_work(&w, RP_TRANSFER);
    now = 550;
    replay_work(&w, RP_COMPUTE);
    now = 560;
    replay_work(&w, RP_GRAPHICS);
    now = 599;
    replay_account(&w, replay_clock_ns());
    assert(reads == 6 && t.transitions == 4 && replay_elapsed(&t) == 599);
    assert(t.ns[RP_SETUP] == 5 && t.ns[RP_GRAPHICS] == 84);
    assert(t.ns[RP_TRANSFER] == 500 && t.ns[RP_COMPUTE] == 10);
    assert(t.work[RP_GRAPHICS] == 10001);
    t.checked = 9;
    t.reused = 4;
    replay_accumulate(&sum, &t);
    replay_accumulate(&sum, &t);
    assert(sum.packets == 2 && sum.transitions == 8 && replay_elapsed(&sum) == 1198);
    assert(sum.checked == 18 && sum.reused == 8 && sum.work[RP_TRANSFER] == 2);
}

int main(void) {
    test_state();
    test_phases();
    puts("replay_ops: OK");
    return 0;
}
