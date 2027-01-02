#include <assert.h>
#include <stdio.h>
#include "../npu_out_dl.h"
#include "../set_reuse_rule.h"

int main(void) {
    // DM_VK_NPU_OUT_DL: only the exact opt-in, never under DM_VK_SAFE.
    assert(!npu_out_dl_env(NULL, 0));
    assert(!npu_out_dl_env("", 0));
    assert(!npu_out_dl_env("0", 0));
    assert(!npu_out_dl_env("yes", 0));
    assert(npu_out_dl_env("1", 0));
    assert(!npu_out_dl_env("1", 1));

    // The copy runs whole or not at all, and one failure latches off.
    npu_out_dl s = {0};
    assert(!npu_out_dl_use(&s, 1024, 2048, 2048));
    s.wanted = 1;
    assert(npu_out_dl_use(&s, 1024, 2048, 2048));
    assert(npu_out_dl_use(&s, 2048, 2048, 2048));
    assert(!npu_out_dl_use(&s, 0, 2048, 2048));
    assert(!npu_out_dl_use(&s, 4096, 2048, 8192));  // past the result
    assert(!npu_out_dl_use(&s, 4096, 8192, 2048));  // past the copy
    npu_out_dl_fail(&s);
    assert(!npu_out_dl_use(&s, 1024, 2048, 2048));
    npu_out_dl_fail(&s);  // latching twice stays latched
    assert(!npu_out_dl_use(&s, 1024, 2048, 2048));

    // DM_VK_SET_REUSE: the env decides when set, DM_VK_SAFE vetoes.
    const uint32_t v = SET_REUSE_VENDOR, d = SET_REUSE_DEVICE;
    assert(set_reuse_rule("1", 0, 0x13b5, 0x1234, 0, 0));   // forced anywhere
    assert(!set_reuse_rule("1", 1, v, d, 1, 8));            // safe vetoes
    assert(!set_reuse_rule("0", 0, v, d, 1, 8));            // kill switch
    assert(!set_reuse_rule("yes", 0, v, d, 1, 8));          // not a force
    // Unset: only the tested GPU under Qualcomm's driver.
    assert(set_reuse_rule(NULL, 0, v, d, 1, 8));
    assert(set_reuse_rule("", 0, v, d, 1, 4));
    assert(!set_reuse_rule(NULL, 1, v, d, 1, 8));
    assert(!set_reuse_rule(NULL, 0, 0x13b5, d, 1, 8));      // other vendor
    assert(!set_reuse_rule(NULL, 0, v, 0x44050002, 1, 8));  // other Adreno
    assert(!set_reuse_rule(NULL, 0, v, d, 0, 8));           // Turnip et al.
    assert(!set_reuse_rule(NULL, 0, v, d, 1, 3));           // degenerate limit
    assert(!set_reuse_rule(NULL, 0, v, d, 1, 0));

    puts("PASS: NPU out-part copy opt-in, whole-copy guard and failure latch");
    puts("PASS: set reuse env force/kill, safe veto and tested-GPU default");
    return 0;
}
