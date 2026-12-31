// Host + ARM64. Model only the live fields used by replay_ops.h.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { OP_BIND_STATE, OP_BIND_VATTR, OP_BIND_VSTREAM, OP_BIND_VBUF,
       OP_BIND_VBUF1, OP_BIND_UBO_SMALL, OP_BIND_TEX1, NTEX = 256 };
typedef struct { uint64_t addr,size; } NVNbufferRange;
typedef struct { uint32_t index,size; uint64_t addr; } p_bind_vbuf1;
typedef struct { uint16_t stage,index; uint32_t size; uint64_t addr; } p_bind_ubo_small;
typedef struct { int32_t stage,index; uint64_t addr,size; } p_bind_buf;
typedef struct { int32_t stage,first; uint64_t h[1]; } p_bind_handles;
static inline const p_bind_handles *bind_rec(uint32_t op, const void *a, p_bind_handles *t) {
    assert(op==OP_BIND_TEX1);
    memcpy(t,a,sizeof *t);
    return t;
}
typedef struct { uint64_t target : 3, mask : 61; } blend_st;
typedef struct { uint32_t stride, divisor; } vs_st;
typedef struct { int32_t kind; uint8_t bytes[24]; } p_bind_state;
typedef struct { int32_t first, n; uint32_t st[32]; } p_bind_vattr;
typedef struct { int32_t first, n; vs_st st[16]; } p_bind_vstream;
static int g_d_init, memo;
static uint64_t g_pso_gen;
static int pso_memo_on(void) { return memo; }
static struct {
    blend_st blend[8];
    uint32_t color, chmask, ms, poly, ds, attr[16];
    int nattr, nstream;
    vs_st stream[16];
    NVNbufferRange vbuf[16];
    p_bind_buf ubo[6][16];
    uint64_t tex[6][NTEX];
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

static void test_vertex_update(void) {
    unsigned seed = 42;
    memset(&D, 0, sizeof D);
    g_d_init = 0;
    p_bind_vattr a = { .n = 1, .st = {4} };
    assert(!replay_vertex_update(OP_BIND_VATTR, &a));
    g_d_init = 1;
    assert(!replay_vertex_update(OP_BIND_VATTR, &a));
    assert(!replay_vertex_update(OP_BIND_VBUF, &a));
    for (int n = 1; n <= 16; n++) {
        memset(&D, 0, sizeof D);
        D.nattr = D.nstream = a.n = n;
        p_bind_vstream b = {.n = n};
        for (int i = 0; i < 100; i++) {
            seed = 1664525u * seed + 1013904223u;
            memo = i & 1;
            uint64_t old = g_pso_gen;
            a.st[seed % n] ^= 1;
            assert(!replay_state_matches(OP_BIND_VATTR, &a));
            assert(replay_vertex_update(OP_BIND_VATTR, &a));
            assert(replay_state_matches(OP_BIND_VATTR, &a));
            b.st[seed % n].stride ^= 4;
            assert(!replay_state_matches(OP_BIND_VSTREAM, &b));
            assert(replay_vertex_update(OP_BIND_VSTREAM, &b));
            assert(replay_state_matches(OP_BIND_VSTREAM, &b));
            assert(g_pso_gen == old + 2u * memo);
            for (int j=n; j<16; j++)
                assert(!D.attr[j] && !D.stream[j].stride && !D.stream[j].divisor);
        }
        b.n = n - 1;
        assert(!replay_vertex_update(OP_BIND_VSTREAM, &b));
    }
    a.n = D.nattr = -1;
    assert(!replay_vertex_update(OP_BIND_VATTR, &a));
    a.n = D.nattr = 17;
    assert(!replay_vertex_update(OP_BIND_VATTR, &a));
    assert(replay_cursor(300,299) == 300 && replay_cursor(300,301) == 301);
}

static void test_compact(void) {
    p_bind_vbuf1 v = {15,65537,UINT64_C(0xabc123456)};
    p_bind_ubo_small u = {5,15,32770,UINT64_C(0x9988776655)};
    p_bind_handles b = {5,255,{77}};
    uint64_t old = g_pso_gen;
    assert(!replay_compact(OP_BIND_VBUF,NULL));
    assert(replay_compact(OP_BIND_VBUF1,&v));
    assert(replay_compact(OP_BIND_UBO_SMALL,&u));
    assert(replay_compact(OP_BIND_TEX1,&b));
    assert(D.vbuf[15].addr==v.addr && D.vbuf[15].size==v.size);
    p_bind_buf p = D.ubo[5][15];
    assert(p.stage==5 && p.index==15 && p.addr==u.addr && p.size==u.size);
    assert(D.tex[5][255]==77);
    D.tex[5][255]=0;
    assert(replay_compact(OP_BIND_TEX1,&b) && D.tex[5][255]==77);
    b.stage=-1; b.h[0]=1; v.index=16; u.stage=6;
    assert(replay_compact(OP_BIND_TEX1,&b) && D.tex[5][255]==77);
    assert(replay_compact(OP_BIND_VBUF1,&v) && replay_compact(OP_BIND_UBO_SMALL,&u));
    assert(old==g_pso_gen);
}

static void test_phases(void) {
    replay_totals t = { .packets = 1 }, sum = {0};
    replay_walk w = { &t, replay_clock_ns(), RP_SETUP, 1, 1 };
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
    now = 600;
    replay_work(&w, RP_TARGET);
    now = 630;
    replay_work(&w, RP_GRAPHICS);
    assert(replay_elapsed(&t) == 630 && t.ns[RP_TARGET] == 30);
    t.image_ns = 11;
    t.upload_ns = 12;
    t.wait_ns = 13;
    t.fast_binds = 21;
    t.vertex_updates = 5;
    t.checked = 9;
    t.reused = 4;
    replay_submit_time(&t,125,1);
    replay_submit_time(&t,55,0);
    t.compact=12; t.groups=3;
    replay_accumulate(&sum, &t);
    replay_accumulate(&sum, &t);
    assert(sum.packets == 2 && sum.transitions == 12 && replay_elapsed(&sum) == 1260);
    assert(sum.image_ns == 22 && sum.upload_ns == 24 && sum.wait_ns == 26);
    assert(sum.fast_binds == 42 && sum.vertex_updates == 10);
    assert(sum.compact==24 && sum.groups==6);
    assert(sum.peak_ns==125 && sum.target_ns==250 && sum.mid_ns==110);
    assert(sum.checked == 18 && sum.reused == 8 && sum.work[RP_TRANSFER] == 2);
}

int main(void) {
    test_state();
    test_phases();
    test_vertex_update();
    test_compact();
    puts("replay_ops: OK");
    return 0;
}
