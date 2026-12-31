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
    assert(mip_source_ok(65536, 1, 1));
    assert(!mip_source_ok(65536, 1, 0));
    assert(!mip_source_ok(524288, 0, 1));
    assert(!mip_source_ok(524287, 1, 0));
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
    assert(mip_pool_merge(&id, 12, mask) == 2);
    id.pending = 1024;
    mask = mip_pool_merge(&id, 12, mask);
    assert(mip_pool_bits(mask) == 32 && mip_pool_allowed(mask,4,90,11,0,11,0,90));
    assert(!mip_pool_allowed(mask | 32,4,90,11,0,11,0,90));
    assert(!mip_pool_allowed(mask,4,90,11,1,10,0,90));
    assert(!mip_pool_allowed(mask,4,90,11,0,11,1,89));
    assert(!mip_pool_allowed(mask,4,129,11,0,11,0,129));
    assert(!mip_pool_allowed(mip_pool_merge(&id,13,mask),4,90,11,0,11,0,90));
    assert(mip_slice_layers(0,4) == 0 && mip_slice_layers(262144,0) == 0);
    assert(mip_slice_layers(262144,90) == 8 && mip_slice_layers(262144,3) == 3);
    assert(mip_slice_layers(3u<<20,7) == 1);
    assert(mip_view_base(1) == 1 && mip_view_base(0) == 0);
}

int main(void) {
    test_pool();
    test_levels();
    test_budget();
    test_module();
    test_mixed();
    test_views();
    puts("mip stream ranges, eligibility and frame budgets passed");
    return 0;
}
