// DM_VK_NPU_OUT_DL=1 (gfx_vk_npu.inc, off by default): the out-part
// reads a device-local copy of the NPU's result instead of the mapped
// buffer the NPU wrote. Measured on the Y700 (2027-01-02) it is
// slower: out_us 1207 -> 1382 us, about 14% worse, so the copy costs
// more than the mapped reads it replaces there and the launcher note
// says so. It stays only as a retest on other devices -- the copy is
// recorded inside the out-part's timed span, so out_us carries it
// either way.
// Only the exact opt-in turns it on, DM_VK_SAFE keeps it off, and one
// allocation or descriptor failure latches it off for the session:
// the mapped path is the recovery, never a retry loop.
#pragma once
#include <stdint.h>
#include <string.h>

typedef struct {
    int wanted;        // the env asked for it and DM_VK_SAFE did not veto
    int failed;        // latched: a buffer or set could not be made
    uint64_t copies;   // frames recorded through the copy
    uint64_t fallbacks;// frames that wanted it and ran mapped instead
} npu_out_dl;

static inline int npu_out_dl_env(const char *env, int safe) {
    return !safe && env && !strcmp(env, "1");
}

// Whether this dispatch may record the copy: wanted, not latched off,
// and the copy fits both buffers whole. A partial copy would leave
// the out-part reading a mix of this frame's result and an older one,
// so any shortfall is the mapped path, not a shorter copy.
static inline int npu_out_dl_use(const npu_out_dl *s, uint64_t bytes,
                                 uint64_t res_bytes, uint64_t dl_bytes) {
    return s->wanted && !s->failed && bytes > 0 &&
           bytes <= res_bytes && bytes <= dl_bytes;
}

static inline void npu_out_dl_fail(npu_out_dl *s) { s->failed = 1; }
