#include <assert.h>
#include <stdio.h>
#include "../npu_rt.h"
#include "../npu_balance.h"

int main(void) {
    for (uint32_t total = 1; total <= 4096; ++total) {
        const uint32_t npu = npu_parallel_rows(total, -1);
        assert(npu > 0 && npu <= total && total - npu == total / 4);
        assert(npu_parallel_rows(total, 0) == total);
        assert(npu_parallel_rows(total, total + 1) == total);
        assert(npu_parallel_rows(total, 1) == 1);
        assert(npu_parallel_rows(total, npu) == npu);
    }
    assert(npu_parallel_rows(23, -1) == 18);
    for (uint32_t total = 12; total <= 128; total++) {
        uint32_t base = npu_parallel_rows(total, -1);
        for (uint32_t k = base - 2; k <= base + 3 && k < total; k++) {
            npu_balance gpu = {0}, dsp = {0}, mixed = {0};
            assert(!npu_balance_sample(&gpu, 0, 0, 0, 300, 200));
            assert(!npu_balance_sample(&gpu, 12000, 800, 1500, 300, 200));
            assert(!npu_balance_sample(&gpu, 1700, 18000, 1900, 300, 200));
            for (int i = 1; i <= NPU_BALANCE_WINDOW; i++) {
                assert(npu_balance_next(&gpu, total, k) == k);
                assert(npu_balance_sample(&gpu, 950, 700, 1750, 300, 200) == (i == NPU_BALANCE_WINDOW));
                npu_balance_sample(&dsp, 2400, 50, 1300, 300, 200);
                npu_balance_sample(&mixed, 2400, i % 2 ? 50 : 800, 1300, 300, 200);
            }
            assert(npu_balance_next(&gpu, total, k) == (k == base - 2 ? k : k - 1));
            assert(npu_balance_next(&dsp, total, k) == (k == base + 3 || k + 1 >= total ? k : k + 1));
            assert(npu_balance_next(&mixed, total, k) == k);
        }
    }
    // The measured 20/4 split (gpu 2.0 ms, htp 1.5 ms) now votes to
    // move a row and the bound lets it; a near-balanced split does not.
    {
        npu_balance b = {0};
        for (int i = 0; i < NPU_BALANCE_WINDOW; i++)
            npu_balance_sample(&b, 2000, 50, 1500, 300, 200);
        assert(npu_balance_valid(24, 20) && npu_balance_next(&b, 24, 20) == 21);
        npu_balance even = {0};
        for (int i = 0; i < NPU_BALANCE_WINDOW; i++)
            npu_balance_sample(&even, 1700, 50, 1500, 300, 200);
        assert(npu_balance_next(&even, 24, 20) == 20);
    }
    assert(npu_balance_valid(23, 21) && !npu_balance_valid(23, 22) && !npu_balance_valid(23, 0));
    assert(!npu_balance_valid(23, 23) && !npu_balance_valid(1, 1));
    assert(npu_report_state(1,0,0,0,0,0) == NPU_STAT_WAITING);
    assert(npu_report_state(1,0,0,0,0,1) == NPU_STAT_ACTIVE);
    assert(npu_report_state(1,0,0,0,1,99) == NPU_STAT_WAITING);
    assert(npu_report_state(1,0,1,0,0,99) == NPU_STAT_FAILED);
    assert(npu_report_state(1,0,0,1,0,99) == NPU_STAT_FALLBACK);
    assert(npu_report_state(1,1,1,1,1,99) == NPU_STAT_WATCHDOG);
    assert(npu_report_state(0,1,1,1,1,99) == NPU_STAT_OFF);
    puts("PASS: NPU feedback bounds, noise rejection and activation status");
    puts("PASS: NPU and GPU row ranges, manual overrides and full graph");
    return 0;
}
