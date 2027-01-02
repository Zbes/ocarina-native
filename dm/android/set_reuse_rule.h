// Whether descriptor-set reuse through dynamic uniform buffers
// (gfx_vk_draw.inc set_reuse, DM_VK_SET_REUSE) is on. The env decides
// when it is set at all: "1" forces it, anything else (the kill
// switch "0" included) keeps it off, and DM_VK_SAFE vetoes even the
// force, so a bisect run is the plain path. Unset, it is on only on
// the one GPU the path has run on -- the Adreno 830 (vendor 0x5143,
// device 0x44050001) under Qualcomm's own driver, the Y700 4th gen
// and the Pad 3 -- with a usable dynamic-uniform limit. Every other
// device keeps the plain path until someone runs it there and widens
// this. The 2027-01-02 Y700 logs put stage_set at 2-5 ms a frame
// (draw_phases sets_ms, set_write_ms 0.6-1.5 ms of it), which is the
// cost this is after; the one-time price is the pipeline cache and
// start-up list missing once, as the set layouts change.
#pragma once
#include <stdint.h>
#include <string.h>

enum { SET_REUSE_VENDOR = 0x5143, SET_REUSE_DEVICE = 0x44050001 };

static inline int set_reuse_rule(const char *env, int safe, uint32_t vendor,
                                 uint32_t device, int qcom_driver,
                                 uint32_t dyn_limit) {
    if (safe) return 0;
    if (env && *env) return !strcmp(env, "1");
    return vendor == SET_REUSE_VENDOR && device == SET_REUSE_DEVICE &&
           qcom_driver && dyn_limit >= 4;
}
