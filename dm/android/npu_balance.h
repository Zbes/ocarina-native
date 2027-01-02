// Bounded feedback for an upscaler graph. Never change its shape mid-session.
#pragma once
#include <stdint.h>
#include "npu_rt.h"

enum { NPU_BALANCE_WINDOW = 24 };
typedef struct { char key[17]; uint32_t total, rows; } npu_profile;
typedef struct {
    unsigned count, to_npu, to_gpu;
    uint32_t gpu_us, wait_us, inference_us, in_us, out_us;
} npu_balance;

static inline int npu_balance_valid(uint32_t total, uint32_t rows) {
    uint32_t base = npu_parallel_rows(total, -1);
    // The upward bound is base+3 (was base+2): at the measured 20/4
    // split the GPU part ran 2.0 ms against the HTP's 1.5 ms and the
    // balance sat on the bound, proposed fixed, with the GPU the
    // bottleneck. The downward bound is unchanged.
    return total >= 12 && total <= 128 && rows > 0 && rows < total
        && rows + 2 >= base && rows <= base + 3;
}

// The GPU-side gap spans the event wait, not the delay until GPU input is ready.
// in/out are the GPU in-part and out-part around it, counted for the log
// only: the split decision below does not read them, so a sample with
// implausible in/out still balances on gpu/gap/htp as before.
// Ignore tiny intervals, long stalls and mixed outcomes rather than chase a spike.
static inline int npu_balance_sample(npu_balance *b, uint32_t gpu, uint32_t gap, uint32_t htp,
                                     uint32_t in, uint32_t out) {
    if (!gpu || !htp || gpu > 10000 || gap > 10000 || htp > 10000 || b->count >= NPU_BALANCE_WINDOW)
        return 0;
    b->gpu_us += gpu; b->wait_us += gap; b->inference_us += htp;
    if (in <= 10000) b->in_us += in;
    if (out <= 10000) b->out_us += out;
    if (gap > 400 && gap * 4 > htp) b->to_gpu++;
    // 200 us of GPU excess votes to move a row (was 500): the measured
    // 2.0/1.5 ms split clears it, a balanced split does not. The
    // 3/4-of-window vote in npu_balance_next still guards the move.
    else if (gap < 150 && gpu > htp + 200) b->to_npu++;
    return ++b->count == NPU_BALANCE_WINDOW;
}

static inline uint32_t npu_balance_next(const npu_balance *b, uint32_t total, uint32_t rows) {
    if (!npu_balance_valid(total, rows) || b->count != NPU_BALANCE_WINDOW) return rows;
    uint32_t next = rows;
    if (4 * b->to_gpu >= 3 * b->count) --next;
    else if (4 * b->to_npu >= 3 * b->count) ++next;
    return npu_balance_valid(total, next) ? next : rows;
}

enum { NPU_STAT_OFF, NPU_STAT_WAITING, NPU_STAT_ACTIVE, NPU_STAT_FAILED, NPU_STAT_WATCHDOG, NPU_STAT_FALLBACK };
static inline int npu_report_state(int on, int watchdog, int failed, int fallback,
                                  int building, uint64_t completed) {
    if (!on) return NPU_STAT_OFF;
    if (watchdog) return NPU_STAT_WATCHDOG;
    if (failed) return NPU_STAT_FAILED;
    if (fallback) return NPU_STAT_FALLBACK;
    if (building || !completed) return NPU_STAT_WAITING;
    return NPU_STAT_ACTIVE;
}
