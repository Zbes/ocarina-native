#include <assert.h>
#include <stdio.h>
#include "../mip_stream.h"

static void test_levels(void) {
    for (unsigned n = 4; n <= 12; ++n) {
        mip_range all = mip_levels(MIP_ALL, n), tail = mip_levels(MIP_PREVIEW, n);
        mip_range base = mip_levels(MIP_TOP, n);
        assert(all.first == 0 && all.end == n && tail.first == 1 && tail.end == n);
        assert(base.first == 0 && base.end == tail.first);
        for (unsigned i = 0; i < n; ++i)
            assert((i >= tail.first && i < tail.end) + (i >= base.first && i < base.end) == 1);
    }
    assert(mip_base_bytes(1024, 1024, 11, 4, 4, 16) == 1048576);
    assert(mip_base_bytes(512, 512, 10, 8, 8, 16) == 65536);
    assert(!mip_base_bytes(512, 512, 10, 10, 10, 16));
    assert(!mip_source_ok(65536, 1, 1));
    assert(mip_source_ok(65536, 1, 0));
    assert(!mip_source_ok(524288, 0, 0));
    assert(mip_source_ok(524287, 1, 0));
    assert(mip_source_ok(524288, 1, 0));
    assert(mip_base_bytes(2048, 2048, 12, 4, 4, 16) == 4194304);
    assert(mip_base_bytes(1001, 1001, 9, 4, 4, 8) == 251 * 251 * 8);
    assert(!mip_base_bytes(128, 128, 8, 4, 4, 16));
    assert(!mip_base_bytes(4096, 4096, 12, 4, 4, 16));
    assert(!mip_base_bytes(1024, 1024, 1, 4, 4, 16));
    assert(!mip_base_bytes(1024, 1024, 11, 1, 1, 4));
    assert(!mip_base_bytes(1024, 1024, 11, 0, 0, 8));
}

static void test_budget(void) {
    mip_ledger q = {0};
    assert(!mip_grant(&q, 9, 10, 1, 262144));
    for (int i = 0; i < 4; ++i) assert(mip_grant(&q, 10, 10, i + 1, 262144));
    assert(!mip_grant(&q, 10, 10, 5, 131072));
    assert(!mip_grant(&q, 11, 11, 6, 4194304));
    assert(mip_grant(&q, 11, 10, 5, 131072));
    assert(!mip_grant(&q, 11, 10, 7, 1048576)); // reserved for 12
    assert(!mip_grant(&q, 12, 12, 8, 131072));
    assert(mip_grant(&q, 12, 10, 7, 1048576));
    assert(!mip_grant(&q, 12, 11, 6, 4194304));
    assert(mip_grant(&q, 13, 11, 6, 4194304));
    assert(!mip_grant(&q, 13, 12, 8, 131072));
    assert(!mip_grant(&q, 14, 14, 9, 131072));
    assert(mip_grant(&q, 15, 14, 9, 131072)); // 8 was never used again
    assert(!mip_grant(&q, 15, 10, 10, 1048576));
    assert(mip_grant(&q, 18, 17, 11, 1048576)); // 10 expired during skipped presents
}

static void test_module(void) {
    const uint32_t sample = (5u << 16) | 87u;
    uint32_t words[] = {0x07230203u, 0, 0, 0, 0, sample, 0, 0, 0, 0, 0, 0};
    assert(mip_shader_implicit(words, 10));
    assert(!mip_shader_implicit(words, 9));
    assert(!mip_shader_implicit(words, 11));
    assert(!mip_shader_implicit(NULL, 10));
    const unsigned forbidden[] = {60, 88, 89, 95, 96, 98, 99, 103, 105, 252, 305, 320, 4416};
    for (unsigned i = 0; i < sizeof forbidden / sizeof *forbidden; ++i) {
        words[10] = (1u << 16) | forbidden[i];
        assert(!mip_shader_implicit(words, 11));
    }
    words[5] = (6u << 16) | 87u;
    words[10] = 0; // ImageOperands None
    assert(mip_shader_implicit(words, 11));
    words[10] = 1; // truncated Bias
    assert(!mip_shader_implicit(words, 11));
    words[5] = (7u << 16) | 87u;
    words[10] = 1; // Bias
    assert(mip_shader_implicit(words, 12));
    words[10] = 8; // ConstOffset
    assert(!mip_shader_implicit(words, 12));
}

static void test_mixed(void) {
    // Set 1 binding 63 uses implicit LOD. Binding 3 is queried via OpImage.
    // Reusing the first descriptor for both must disqualify the preview.
    uint32_t w[] = {
        0x07230203u, 0, 0, 20, 0,
        (4u<<16)|15u, 4, 15, 0,
        (4u<<16)|71u, 1, 33, 63,
        (4u<<16)|71u, 1, 34, 1,
        (4u<<16)|71u, 2, 34, 1,
        (4u<<16)|71u, 2, 33, 3,
        (4u<<16)|61u, 9, 3, 1,
        (5u<<16)|87u, 9, 4, 3, 10,
        (4u<<16)|61u, 9, 5, 2,
        (4u<<16)|100u, 9, 6, 5,
        (4u<<16)|104u, 9, 7, 6,
        (1u<<16)|252u
    };
    const size_t n = sizeof w / sizeof *w - 1;
    assert(!mip_shader_implicit(w, n));
    assert(mip_mixed_bindings(w, n) == (UINT64_C(1)<<63));
    assert(!mip_mixed_bindings(w, n - 1)); // incomplete instruction
    assert(!mip_mixed_bindings(w, n + 1)); // discard
    w[n] = (1u<<16)|99u; // storage write
    assert(!mip_mixed_bindings(w, n + 1));
    w[n-9] = 1; // second load from the sampled binding
    assert(!mip_mixed_bindings(w, n));
    w[n-9] = 13; // unknown descriptor
    assert(!mip_mixed_bindings(w, n));
    w[n-9] = 2;
    w[12] = 64; // outside the tracked binding mask
    assert(!mip_mixed_bindings(w, n));
    w[12] = 63;
    w[16] = 0; // different descriptor set
    assert(!mip_mixed_bindings(w, n));
    w[16] = 1;
    w[3] = 65537;
    assert(!mip_mixed_bindings(w, n));
}

static void test_traffic(void) {
    mip_traffic t = {0};
    for (int n = 0; n < 697; ++n) mip_charge(&t, 10, 648340, 452682);
    assert(t.crowded == 1 && mip_hold(&t,10,9));
    assert(mip_hold(&t,11,10) && !mip_hold(&t,12,10));
    mip_charge(&t,12,65536,93000000);
    assert(t.crowded == 2 && mip_hold(&t,12,11));
    assert(!mip_hold(&t,13,10) && t.grace == 1 && t.held == 3);
    assert(!mip_hold(&t,16,15) && mip_hold(&t,16,17));
    for (int n=0; n<32; ++n) mip_charge(&t,16,1024,1);
    assert(mip_hold(&t,16,15) && !mip_hold(&t,17,15));
}

static void test_restore(void) {
    mip_traffic t = {0};
    mip_ledger q = {0};
    const size_t unit = 256u << 10;
    // A previously delayed preview should not rejoin a scene upload
    // just because the old three-present grace period has elapsed.
    mip_charge(&t,10,415u<<20,337750000);
    mip_charge(&t,10,unit,200000);
    assert(t.bursts==1 && !mip_plan_restore(&t,&q,10,6,1,unit,8));
    assert(!mip_plan_restore(&t,&q,11,10,1,unit,8));
    assert(mip_plan_restore(&t,&q,12,10,1,unit,8)==4);
    assert(!mip_plan_restore(&t,&q,12,10,2,unit,1) && q.next==2);
    assert(!mip_plan_restore(&t,&q,13,10,1,unit,4) && q.reserved==2);
    assert(mip_plan_restore(&t,&q,13,10,2,unit,1)==1);
    assert(mip_plan_restore(&t,&q,13,10,3,unit,1)==1);
    assert(!mip_plan_restore(&t,&q,13,10,4,unit,1));
    assert(mip_plan_restore(&t,&q,14,10,1,unit,8)==8);
    assert(t.throttled==3 && !t.recovery && t.blocked==4);
    // A long sequence of bursts still permits an aged request. Layers
    // larger than the reduced budget cannot be split in the middle.
    for (unsigned i=0;i<6;++i) {
        mip_charge(&t,20+i,1,16000000);
        assert(!mip_plan_restore(&t,&q,20+i,20,5,3u<<20,4));
    }
    mip_charge(&t,26,1,16000000);
    assert(mip_plan_restore(&t,&q,26,20,5,3u<<20,4)==1);
    assert(!mip_plan_restore(&t,&q,26,20,6,unit,1));
    assert(mip_plan_restore(&t,&q,30,20,7,unit,8)==8);
    assert(!t.recovery && !t.spill && !q.reserved && t.bursts==8);
    // A real upload already costing 1ms stops the next optional job.
    assert(mip_plan_restore(&t,&q,31,20,7,unit,1)==1);
    mip_charge(&t,31,unit,1000000);
    assert(!mip_plan_restore(&t,&q,31,20,8,unit,1));
    assert(mip_plan_restore(&t,&q,32,20,8,unit,1)==1);
    assert(!mip_plan_restore(&t,&q,32,20,8,0,1));
    assert(!mip_plan_restore(&t,&q,32,20,8,unit,0));
}

static void test_restore_backlog(void) {
    mip_traffic t = {0};
    mip_ledger q = {0};
    const size_t small = 128u << 10;
    for (unsigned i=1;i<=12;++i)
        assert(mip_plan_restore(&t,&q,10,1,i,small,1)==(i<=4));
    assert(q.next==5 && q.backlog==8);
    for (unsigned i=5;i<=18;++i) {
        unsigned n=mip_plan_restore(&t,&q,11,1,i,small,1);
        assert(n==(i<=10));
        if (n) mip_charge(&t,11,small,30000);
    }
    assert(q.jobs==6 && t.drained==2 && q.bytes==(768u<<10));
    for (unsigned i=11;i<=14;++i) {
        assert(mip_plan_restore(&t,&q,12,1,i,small,1)==1);
        mip_charge(&t,12,small,125000);
    }
    assert(!mip_plan_restore(&t,&q,12,1,15,small,1) && t.drained==2);
    // No stale headroom is carried across a gap.
    for (unsigned i=1;i<=5;++i)
        assert(mip_plan_restore(&t,&q,20,1,i,small,1)==(i<=4));
}

static void test_cold_surges(void) {
    mip_traffic t = {0};
    mip_ledger q = {0};
    const unsigned unit = 128u << 10;
    // Y700 entry, 225.61 MiB in 310 uploads, followed by a second burst.
    assert(!mip_base_bytes(256,512,9,4,4,16));
    assert(!mip_narrow_base(&t,1,256,512,9,4,4,16));
    for (unsigned i=0; i<310; ++i) mip_charge(&t,10,763126,193871);
    assert(t.surges==1 && t.bursts==1);
    assert(!mip_plan_restore(&t,&q,10,3,7,unit,1) && t.surge_holds==1 && q.next==7);
    assert(!mip_narrow_base(&t,10,255,512,9,4,4,16));
    assert(!mip_narrow_base(&t,10,256,512,1,4,4,16));
    assert(!mip_narrow_base(&t,10,256,512,9,1,1,4));
    assert(!mip_narrow_base(&t,10,256,2048,9,4,4,16));
    assert(!mip_narrow_base(&t,10,512,512,9,4,4,16));
    assert(!mip_narrow_base(&t,11,256,512,9,4,4,16));
    for (unsigned i=0; i<8; ++i) {
        assert(mip_offer_top(&t,10)==(i<4));
        assert(mip_narrow_base(&t,10,256,512,9,4,4,16)==unit);
        mip_narrow_note(&t,unit);
    }
    assert(t.offer_skips==4 && t.narrow_count==8 && t.narrow_bytes==(1u<<20));
    assert(!mip_narrow_base(&t,10,256,512,9,4,4,16));
    mip_charge(&t,11,272u<<20,349690000);
    assert(t.prior_surge && t.surges==2 && mip_offer_top(&t,11));
    assert(!mip_narrow_base(&t,11,256,512,9,4,4,16));
    assert(mip_plan_restore(&t,&q,11,3,7,unit,1)==1);
    // Even a texture used only on isolated peaks gets a turn after aging.
    mip_charge(&t,18,209u<<20,158760000);
    assert(!t.prior_surge && t.surges==3);
    assert(mip_plan_restore(&t,&q,18,6,8,unit,1)==1);
    for (unsigned i=0; i<4; ++i) {
        assert(mip_narrow_base(&t,18,1024,256,9,4,4,16)==2*unit);
        mip_narrow_note(&t,2*unit);
    }
    assert(t.narrow_jobs==4 && !mip_narrow_base(&t,18,256,256,9,4,4,16));
    assert(mip_offer_top(&t,19));
    mip_charge(&t,28,4096,10000);
    for (int i=0; i<20; ++i) assert(mip_offer_top(&t,28));
    assert(!mip_narrow_base(&t,28,256,512,9,4,4,16));
    puts("PASS: cold scene upload budgets, narrow previews, bounded offers and aged progress");
}

// Model a scene with 516 newly visible previews. Synthetic costs exercise
// the scheduler, not the device's frame rate. The 192 KiB jobs can fill a
// fifth slot on inexpensive frames but a sixth would exceed one MiB.
static unsigned restore_scene(int adaptive, unsigned *busy) {
    mip_traffic t = {0};
    mip_ledger q = {0};
    const size_t bytes = 192u << 10;
    unsigned done = 0, seen[516] = {0};
    *busy = 0;
    for (unsigned frame = 1; frame <= 180; frame++) {
        if (frame == 1) mip_charge(&t, frame, 415u<<20, 337750000);
        else if (frame < 12) mip_charge(&t, frame, 6000000, 3200000);
        else if (!(frame % 4)) mip_charge(&t, frame, 2000000, 1500000);
        unsigned before = done;
        for (unsigned i = 0; i < 516; i++) {
            if (seen[i]) continue;
            int admit = adaptive ? (int)mip_plan_restore(&t,&q,frame,1,i+1,bytes,1)
                                 : !mip_hold(&t,frame,1) && mip_grant(&q,frame,1,i+1,bytes);
            if (admit) {
                seen[i] = 1;
                ++done;
                mip_charge(&t,frame,bytes,bytes/2);
            }
        }
        assert((done-before)*bytes <= (1u<<20));
        if (frame < 12) {
            if (adaptive) assert(done-before <= 1);
            *busy += done-before;
        }
        if (done == 516) return frame;
    }
    return 0;
}

static void test_restore_scene(void) {
    unsigned old_busy, new_busy;
    unsigned old_end = restore_scene(0,&old_busy), new_end = restore_scene(1,&new_busy);
    assert(new_end && new_end < old_end && new_busy < old_busy);
    printf("mip scene: busy grants %u -> %u, completion present %u -> %u\n",
           old_busy, new_busy, old_end, new_end);
}

static void test_views(void) {
    assert(mip_whole_view(11, 0, 0, 0, 0));
    assert(mip_whole_view(11, 0, 11, 0, 1));
    assert(!mip_whole_view(11, 1, 10, 0, 1));
    assert(!mip_whole_view(11, 0, 1, 0, 1));
    assert(!mip_whole_view(11, 0, 11, 1, 1));
    assert(!mip_whole_view(11, 0, 11, 0, 2));
}

static void test_pool(void) {
    mip_pool_id id = {.pending = 512};
    uint32_t mask = mip_pool_merge(&id, 11, 0);
    assert(mip_pool_bits(mask) == 2 && mip_pool_allowed(mask,1,1,8,0,8,0,1));
    id.pending = 2;
    mask = mip_pool_merge(&id, 11, mask);
    assert(!mip_pool_allowed(mask,1,1,8,0,8,0,1));
    // A recycled slot has no live read until its new ID is sampled.
    assert(!mip_pool_repeat(&id, 12, mask));
    mask = mip_pool_merge(&id, 12, mask);
    assert(!mask && mip_pool_repeat(&id, 12, mask));
    id.pending = 1024;
    assert(!mip_pool_repeat(&id, 12, mask));
    mask = mip_pool_merge(&id, 12, mask);
    assert(mip_pool_bits(mask) == 32 && mip_pool_allowed(mask,4,90,11,0,11,0,90));
    assert(mip_pool_allowed(mask,4,90,11,0,3,1,89));
    assert(mip_tail_count(11,3) == 2 && mip_tail_count(11,0) == 10);
    assert(mip_tail_count(11,UINT32_MAX) == 10 && mip_tail_count(11,12) == 10);
    assert(!mip_tail_count(1,0) && !mip_tail_count(11,1));
    assert(mip_pool_allowed(mask,4,90,11,0,2,89,UINT32_MAX));
    assert(!mip_pool_allowed(mask,4,90,11,0,1,1,89));
    assert(mip_pool_allowed(mask,4,90,11,0,12,0,91));
    assert(!mip_pool_allowed(mask,4,90,11,1,10,0,90));
    assert(!mip_pool_allowed(mask,4,90,11,0,11,1,90));
    assert(!mip_pool_allowed(mask,4,90,11,0,11,90,0));
    assert(!mip_pool_allowed(mask,4,129,11,0,11,0,129));
    assert(mip_pool_allowed(512,4,90,11,0,7,47,1));
    assert(mip_pool_allowed(512,4,1,11,0,0,0,1));
    assert(mip_pool_allowed(1024,1,1,11,0,0,0,0));
    assert(!mip_pool_allowed(512,4,90,11,0,7,47,2));
    assert(!mip_pool_allowed(512|1024,4,1,11,0,7,0,1));
    assert(mip_pool_check(512,4,90,11,1,0,7,47,1,1,0) == MP_ACCEPT);
    assert(mip_pool_check(1024,1,1,11,4,0,0,0,1,1,0) == MP_ACCEPT);
    assert(mip_pool_check(1024,4,90,11,1,0,0,0,90,1,0) == MP_TYPE);
    assert(mip_pool_check(1024,4,90,11,4,0,0,0,90,0,0) == MP_FORMAT);
    assert(mip_pool_check(1024,4,90,11,4,0,0,0,90,1,1) == MP_STENCIL);
    assert(mip_pool_check(512,1,1,11,8,0,0,0,1,1,0) == MP_TARGET);
    // A later exact read overrides even an established preview. It
    // remains authoritative until the slot changes registration.
    id.pending = 32;
    mask = mip_pool_merge(&id, 12, mask);
    assert(mask == (1024 | 32) && !mip_pool_allowed(mask,4,90,11,0,11,0,90));
    id.pending = 1024;
    mask = mip_pool_merge(&id, 12, mask);
    assert(!mip_pool_allowed(mask,4,90,11,0,11,0,90));
    mask = mip_pool_merge(&id, 0, mask);
    assert(mask == 32 && id.serial == 0 && !id.pending);
    assert(!mip_pool_allowed(mip_pool_merge(&id,13,mask),4,90,11,0,11,0,90));
    mip_ledger stats = {0};
    for (int i=MP_ACCEPT;i<=MP_STENCIL;i++)
        assert(mip_pool_count(&stats, (enum mip_pool_gate)i) == (i==MP_ACCEPT));
    assert(stats.pool_reads == 10 && stats.pool_filtered == 1 && stats.pool_exact == 1);
    assert(stats.pool_subset == 8 && stats.pool_target == 1 && stats.pool_depth == 1 &&
           stats.pool_type == 1 && stats.pool_base == 1 && stats.pool_levels == 1 &&
           stats.pool_layer == 1 && stats.pool_format == 1 && stats.pool_stencil == 1);
    // A real one-level texture receives no invented tail. Restricting a
    // larger image to level zero must not silently widen that view either.
    mip_ledger single = {0};
    static const unsigned cases[][3] = {
        {0,0,0}, {1,0,0}, {1,1,0}, {1,1,1}, {1,1,UINT32_MAX}, {8,1,1}
    };
    for (size_t i=0; i<sizeof cases/sizeof cases[0]; ++i) {
        const unsigned *c=cases[i];
        enum mip_pool_gate gate=mip_pool_check(512,1,1,c[0],1,0,c[2],0,0,1,0);
        assert(gate==MP_LEVELS && !mip_pool_count(&single,gate));
        mip_pool_single(&single,c[0],c[1],c[2]);
    }
    assert(single.pool_levels==6 && single.pool_level_zero==1 &&
           single.pool_level_one==4 && single.pool_view_one==1);
    assert(single.pool_view_default==2 && single.pool_view_explicit==2 && single.pool_view_all==2);
    assert(mip_pool_allowed(512,1,1,8,0,0,0,0));
    assert(mip_pool_allowed(512,1,1,8,0,UINT32_MAX,0,0));
    assert(mip_slice_layers(0,4) == 0 && mip_slice_layers(262144,0) == 0);
    assert(mip_slice_layers(262144,90) == 8 && mip_slice_layers(262144,3) == 3);
    assert(mip_slice_layers(3u<<20,7) == 1);
    assert(mip_view_base(1) == 1 && mip_view_base(0) == 0);
}

int main(void) {
    test_pool();
    test_levels();
    test_traffic();
    test_restore();
    test_restore_backlog();
    test_cold_surges();
    test_restore_scene();
    test_budget();
    test_module();
    test_mixed();
    test_views();
    puts("mip stream ranges, eligibility and frame budgets passed");
    return 0;
}
