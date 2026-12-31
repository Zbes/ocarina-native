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
    words[5] = (7u << 16) | 87u;
    words[10] = 1; // Bias
    assert(mip_shader_implicit(words, 12));
    words[10] = 8; // ConstOffset
    assert(!mip_shader_implicit(words, 12));
}

int main(void) {
    test_levels();
    test_budget();
    test_module();
    puts("mip stream ranges, eligibility and frame budgets passed");
    return 0;
}
