#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct { uint64_t n, used; } stg_t;
#include "../staging_fit.h"

enum { MIB = 1u << 20, CAP = 16u << 20 };
static int replay(int reuse) {
    // 14 MiB leaves a 2 MiB tail. A 15 MiB upload opens block 2.
    // A 1.98 MiB upload then fits only in the first block's tail.
    stg_t blocks[8] = {0};
    unsigned sizes[] = {14 * MIB, 15 * MIB, 2028 * 1024, MIB};
    int count = 0;
    for (unsigned j = 0; j < sizeof sizes / sizeof sizes[0]; ++j) {
        uint64_t off = 0;
        int i = sp_pick_tail(blocks, count, sizes[j], 256, reuse, &off);
        if (i < 0) { assert(count < 8); i = count++; blocks[i].n = CAP; }
        assert(off >= blocks[i].used && off % 256 == 0);
        assert(off + sizes[j] <= blocks[i].n);
        blocks[i].used = off + sizes[j];
    }
    return count;
}

int main(void) {
    {
    sp_retire r = {0};
    stg_t b = {32u*MIB, 17};
    assert(!sp_retire_take(&r,&b,0,1) && b.n && !r.count);
    assert(!sp_retire_take(&r,&b,2,0) && b.n);
    assert(sp_retire_take(&r,&b,1,0) && !b.n && r.owned[0].used == 17);
    assert(!sp_retire_take(&r,&b,0,0));
    b.n = 32u*MIB;
    assert(!sp_retire_take(&r,&b,1,0) && b.n);
    assert(sp_retire_take(&r,&b,0,0) && r.bytes == 64u*MIB);
    r = (sp_retire){0};
    for (unsigned i=0; i<SP_RETIRE_MAX; ++i) {
        b.n=4096;
        assert(sp_retire_take(&r,&b,2,0) && !b.n);
    }
    b.n=1;
    assert(!sp_retire_take(&r,&b,0,0) && b.n==1);
    assert(sp_idle_window(4096,0,0)==4096 && sp_idle_window(4096,1,0)==2048 &&
           sp_idle_window(4096,2,0)==1024 && sp_idle_window(4096,0,1)==512);
    }
    assert(!sp_warm_room(2, 8, 0, 3071, 0));
    assert(!sp_warm_room(2, 8, 0, 8192, 1));
    assert(!sp_warm_room(2, 2, 0, 8192, 0));
    assert(!sp_warm_room(5, 8, 0, 8192, 0));
    unsigned made = 0, blocks = 2;
    while (sp_warm_room(blocks, 8, made, 3072, 0)) { ++blocks; ++made; }
    assert(blocks == 5 && made == 3 && !sp_warm_room(1, 8, made, 8192, 0));
    assert(sp_warm_keep(made, 30, 30, 0) == 3);
    assert(!sp_warm_keep(made, 30, 29, 0));
    assert(!sp_warm_keep(made, 30, 35, 1));
    assert(!sp_warm_keep(made, 30, 30 + SP_WARM_AGE, 0));
    assert(sp_warm_hold_array(2, 3) && sp_warm_hold_array(1, 1));
    assert(!sp_warm_hold_array(3, 3) && !sp_warm_hold_array(2, 0));
    for (int low = 0; low <= 8; ++low)
        for (int trim = 0; trim <= low; ++trim) {
            assert(sp_warm_trim(trim, low, 0) == trim);
            int less = sp_warm_trim(trim, low, 3);
            assert(less >= 0 && less <= trim && trim - less <= 3);
            assert(low - less >= (low < 3 ? low : 3));
        }
    puts("PASS: warm staging headroom, allocation bounds, array sharing and expiry");
    for (unsigned cap = 1; cap <= 8; ++cap) {
        for (unsigned live = 0; live <= cap; ++live) {
            unsigned n = live, extra = 0;
            while (sp_burst_room(n, cap, extra, 6144, 0, 1, extra * 3000000u)) {
                ++n; ++extra;
                assert(n <= cap && extra <= 7);
            }
            assert(n == cap || extra == 7);
            assert(!sp_burst_room(n, cap, extra, 6144, 1, 1, 0));
        }
    }
    assert(!sp_burst_room(4, 8, 3, 8192, 0, 0, 0));
    assert(!sp_burst_room(4, 8, 3, 5119, 0, 1, 0));
    assert(!sp_burst_room(4, 8, 3, 5120, 0, 1, 24000000));
    assert(sp_burst_room(4, 8, 3, 5120, 0, 1, 23999999));
    assert(sp_burst_keep(7, 10, 2709, 5120, 0) == 7);
    assert(sp_burst_keep(7, 10, 2710, 5120, 0) == 3);
    assert(sp_burst_keep(7, 10, 20, 4096, 0) == 3);
    assert(!sp_burst_keep(7, 10, 9, 5120, 0));
    assert(!sp_burst_keep(7, 10, 30, 5120, 1));
    assert(!sp_burst_keep(7, 10, 30, 3000, 0));
    assert(!sp_burst_keep(7, 10, 5410, 5120, 0));
    assert(sp_warm_hold_array(6, 7) && !sp_warm_hold_array(7, 7));
    // A 90-layer burst can consume three 16 MiB prefixes and fit its
    // last layers in an ordinary block without draining the free list.
    const unsigned layer = 626288, bytes = layer * 90;
    unsigned idle = 6, left = bytes;
    while (left > CAP && sp_array_borrow(idle, 7, bytes, 5120, 0)) {
        --idle;
        left -= (CAP / layer) * layer;
    }
    assert(idle == 3 && left > 0 && left <= CAP);
    assert(!sp_array_borrow(3, 7, bytes, 5120, 0));
    assert(!sp_array_borrow(6, 7, bytes, 5119, 0));
    assert(!sp_array_borrow(6, 7, bytes, 5120, 1));
    assert(!sp_array_borrow(6, 7, 32 * MIB - 1, 5120, 0));
    assert(!sp_array_borrow(6, 3, bytes, 5120, 0));
    assert(!sp_array_borrow(7, 7, bytes, 5120, 0)); // already free
    assert(sp_surface_room(5, 5120, 0));
    assert(!sp_surface_room(4, 5120, 0));
    assert(sp_surface_room(6, 2511, 0));
    assert(!sp_surface_room(6, 2303, 0));
    assert(!sp_surface_room(8, 8192, 1));
    puts("PASS: two-slice staging preserves three spare blocks under the pool cap");
    puts("PASS: grouped staging borrows only idle surplus for large arrays");
    puts("PASS: first burst uses only idle pool capacity with pressure and cost limits");
    assert(replay(0) == 3 && replay(1) == 2);
    stg_t b[] = {{CAP, CAP - MIB}, {CAP, CAP - 2 * MIB}, {CAP, 0}};
    uint64_t o = 0;
    assert(sp_pick_tail(b, 3, MIB, 64, 1, &o) == 0 && o == CAP - MIB);
    assert(sp_pick_tail(b, 3, MIB, 64, 0, &o) == 2 && o == 0);
    assert(sp_pick_tail(b, 3, 32, 64, 1, &o) == 2);
    assert(sp_pick_tail(b, 3, CAP + 1, 256, 1, &o) < 0);
    assert(sp_pick_tail(b, 3, 1, 0, 1, &o) < 0);
    assert(sp_pick_tail(b, 3, 0, 64, 1, &o) < 0);
    assert(sp_pick_tail(NULL, 0, MIB, 64, 1, &o) < 0);
    // A three-byte texel needs non-power-of-two alignment. An apparent
    // fit that runs past the end after padding must fail.
    stg_t odd[] = {{576, 193}, {575, 193}};
    assert(sp_pick_tail(odd, 2, 192, 192, 1, &o) == 0 && o == 384);
    assert(sp_pick_tail(odd, 2, 192, 192, 0, &o) < 0);
    assert(sp_pick_tail(odd, 2, 193, 192, 1, &o) < 0);
    stg_t wrap[] = {{UINT64_MAX, UINT64_MAX - 1}, {5, 6}};
    assert(sp_pick_tail(wrap, 2, 1, 64, 1, &o) < 0);

    unsigned grace = SP_GRACE_WINDOWS;
    assert(sp_trim_count(0, &grace) == 0);
    assert(sp_trim_count(5, &grace) == 4);
    assert(sp_trim_count(1, &grace) == 1);
    grace = SP_GRACE_WINDOWS;
    assert(sp_trim_count(0, &grace) == 0);
    assert(sp_trim_count(0, &grace) == 0);
    assert(sp_trim_count(2, &grace) == 2);
    sp_reserve pool = {0};
    assert(sp_reserve_trim(&pool, 6, &grace, 0) == 6);
    sp_grew(&pool, 50000);
    assert(sp_reserve_trim(&pool, 0, &grace, 0) == 0);
    assert(sp_reserve_trim(&pool, 5, &grace, 0) == 4);
    sp_borrow(&pool, 2);
    assert(pool.hits == 0);
    sp_borrow(&pool, 0);
    assert(pool.hits == 1 && pool.holds == 1);
    assert(sp_reserve_trim(&pool, 3, &grace, 0) == 2);
    assert(sp_reserve_trim(&pool, 3, &grace, 0) == 3);
    sp_grew(&pool, 0);
    sp_grew(&pool, 0);
    assert(sp_reserve_trim(&pool, 8, &grace, 0) == 6);
    assert(sp_reserve_trim(&pool, 1, &grace, 0) == 0);
    assert(sp_reserve_trim(&pool, 7, &grace, 1) == 7);
    assert(!pool.remaining && !pool.protected_count);
    sp_grew(&pool, 35250000);
    grace = SP_GRACE_WINDOWS;
    assert(sp_reserve_trim(&pool, 0, &grace, 0) == 0);
    assert(sp_reserve_trim(&pool, 6, &grace, 0) == 4);
    assert(pool.protected_count == 1 && !grace);
    for (int low = 0; low <= 8; ++low) {
        for (unsigned legacy = 0; legacy <= SP_GRACE_WINDOWS; ++legacy) {
            unsigned tmp = legacy;
            sp_reserve r = {0};
            sp_grew(&r, SP_SLOW_NEW_NS);
            int count = sp_reserve_trim(&r, low, &tmp, 0);
            assert(count >= 0 && count <= low && low - count <= 2);
            for (int i = low - count; i > 0; --i) sp_borrow(&r, (unsigned)i - 1);
            assert(r.hits == r.holds && !r.protected_count);
            for (int i = 0; i < 3; ++i) (void)sp_reserve_trim(&r, low, &tmp, 0);
            assert(sp_reserve_trim(&r, low, &tmp, 0) == low);
        }
    }
    puts("PASS: staging reserve hits, expiry, pressure and pool bounds");
    puts("staging tail fit and trim bounds OK");
    return 0;
}
