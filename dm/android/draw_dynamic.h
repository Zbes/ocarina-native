// The replay thread's shadow of the ten graphics dynamic-state commands.
// Compare the complete representation, as the individual bf_same calls do.
#pragma once
#include <stdint.h>
#include <string.h>
#include <vulkan/vulkan_core.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

enum {
    BF_VP = 2, BF_SC = 4, BF_BC = 8, BF_CM0 = 16, BF_CM1 = 32,
    BF_WM0 = 64, BF_WM1 = 128, BF_REF0 = 256, BF_REF1 = 512, BF_DB = 1024,
    BF_DYNAMIC = BF_VP | BF_SC | BF_BC | BF_CM0 | BF_CM1 |
                 BF_WM0 | BF_WM1 | BF_REF0 | BF_REF1 | BF_DB
};
typedef struct {
    VkViewport v;
    VkRect2D sc;
    float bc[4];
    uint32_t cm[2], wm[2], ref[2];
    float db[3];
} dyn_v;
_Static_assert(sizeof(dyn_v) == 92, "dynamic state must have no padding");

static inline int draw_dynamic_match(uint32_t valid, const dyn_v *shadow, const dyn_v *next) {
    if ((valid & BF_DYNAMIC) != BF_DYNAMIC) return 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
    // The final vector overlaps four bytes of the preceding one. No alignment
    // assumption and no read beyond the end of the draw's state on the stack.
    const uint8_t *a = (const uint8_t *)shadow, *b = (const uint8_t *)next;
    uint8x16_t d0 = veorq_u8(vld1q_u8(a), vld1q_u8(b));
    uint8x16_t d1 = veorq_u8(vld1q_u8(a + 16), vld1q_u8(b + 16));
    uint8x16_t d2 = veorq_u8(vld1q_u8(a + 32), vld1q_u8(b + 32));
    uint8x16_t d3 = veorq_u8(vld1q_u8(a + 48), vld1q_u8(b + 48));
    uint8x16_t d4 = veorq_u8(vld1q_u8(a + 64), vld1q_u8(b + 64));
    uint8x16_t d5 = veorq_u8(vld1q_u8(a + 76), vld1q_u8(b + 76));
    uint8x16_t lo = vorrq_u8(vorrq_u8(d0, d1), vorrq_u8(d2, d3));
    return vmaxvq_u8(vorrq_u8(lo, vorrq_u8(d4, d5))) == 0;
#else
    return memcmp(shadow, next, sizeof *shadow) == 0;
#endif
}
