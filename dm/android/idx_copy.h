#pragma once

#include <stdint.h>
#include <string.h>

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define IDX_HAVE_NEON 1
#else
#define IDX_HAVE_NEON 0
#endif

// Preserve the two-pass path for small arrays where setup and horizontal
// reductions can cost more than the second read. Use bytes for both widths.
enum { IDX_NEON_MIN_BYTES = 256 };

// Copy native 16/32-bit indices, keeping the original vertex range semantics.
// Restart is excluded for 16-bit only when rs is set, always for 32-bit.
// If the input is empty or all restarts leave both outputs untouched.
// Source can be unaligned. Never read back the write-combined destination.
static inline int idx_copy_range(void *dst, const void *src, uint32_t count, int isz, int rs,
                                 int enable, uint32_t *mn, uint32_t *mx) {
    const uint8_t *in = src;
    uint8_t *out = dst;
    size_t n = count, bytes = n * (size_t)isz, i = 0;
    int fused = IDX_HAVE_NEON && enable && bytes >= IDX_NEON_MIN_BYTES;
    if (!n) return 0;
    if (!fused) memcpy(dst, src, bytes);
    if (isz == 2) {
        uint16_t lo = UINT16_MAX, hi = 0;
#if IDX_HAVE_NEON
        if (fused) {
            uint16x8_t low = vdupq_n_u16(UINT16_MAX), high = vdupq_n_u16(0);
            // With restart disabled clearing zero leaves zero unchanged.
            uint16x8_t restart = vdupq_n_u16(rs ? UINT16_MAX : 0);
            for (; i + 8 <= n; i += 8) {
                uint8x16_t v = vld1q_u8(in + 2*i);
                vst1q_u8(out + 2*i, v);
                uint16x8_t x = vreinterpretq_u16_u8(v);
                low = vminq_u16(low, x);
                high = vmaxq_u16(high, vbicq_u16(x, vceqq_u16(x, restart)));
            }
            lo = vminvq_u16(low);
            hi = vmaxvq_u16(high);
        }
#endif
        for (; i < n; ++i) {
            uint16_t x;
            memcpy(&x, in + 2*i, 2);
            if (fused) memcpy(out + 2*i, &x, 2);
            uint16_t h = rs && x == UINT16_MAX ? 0 : x;
            lo = x < lo ? x : lo;
            hi = h > hi ? h : hi;
        }
        if (!rs || lo != UINT16_MAX) { *mn = lo; *mx = hi; }
    } else {
        uint32_t lo = UINT32_MAX, hi = 0;
#if IDX_HAVE_NEON
        if (fused) {
            uint32x4_t low = vdupq_n_u32(UINT32_MAX), high = vdupq_n_u32(0);
            uint32x4_t restart = vdupq_n_u32(UINT32_MAX);
            for (; i + 4 <= n; i += 4) {
                uint8x16_t v = vld1q_u8(in + 4*i);
                vst1q_u8(out + 4*i, v);
                uint32x4_t x = vreinterpretq_u32_u8(v);
                low = vminq_u32(low, x);
                high = vmaxq_u32(high, vbicq_u32(x, vceqq_u32(x, restart)));
            }
            lo = vminvq_u32(low);
            hi = vmaxvq_u32(high);
        }
#endif
        for (; i < n; ++i) {
            uint32_t x;
            memcpy(&x, in + 4*i, 4);
            if (fused) memcpy(out + 4*i, &x, 4);
            uint32_t h = x == UINT32_MAX ? 0 : x;
            lo = x < lo ? x : lo;
            hi = h > hi ? h : hi;
        }
        if (lo != UINT32_MAX) { *mn = lo; *mx = hi; }
    }
    return fused;
}
