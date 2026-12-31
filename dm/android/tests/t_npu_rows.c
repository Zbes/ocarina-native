#include <assert.h>
#include <stdio.h>
#include "../npu_rt.h"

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
    puts("PASS: NPU and GPU row ranges, manual overrides and full graph");
    return 0;
}
