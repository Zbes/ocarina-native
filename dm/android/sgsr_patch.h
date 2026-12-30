#ifndef OCARINA_SGSR_PATCH_H
#define OCARINA_SGSR_PATCH_H
#include <stdint.h>

// An 8x8 output group has seven steps on each axis. At a source/output
// ratio <= 3/4, floor(last) - floor(first) <= ceil(7*3/4) = 6.
// Four footprint texels including the halo then fit in a 10x10 patch.
#define SGSR_COMPACT_PATCH 8u
static inline uint32_t sgsr_patch_flag(uint32_t iw, uint32_t ih, uint32_t w, uint32_t h) {
    return iw && ih && (uint64_t)iw * 4 <= (uint64_t)w * 3 &&
                       (uint64_t)ih * 4 <= (uint64_t)h * 3 ? SGSR_COMPACT_PATCH : 0u;
}
#endif
