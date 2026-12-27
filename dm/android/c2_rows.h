#pragma once
#include <stdint.h>
#include <string.h>

// The GPU's c2 constant buffer. Texture lookup alone uses c2_word in
// gfx_vk_draw.inc and does not need this buffer. An image, when bound,
// shadows the combined texture at slots 32 through 40.
enum { C2_ROW = 8, C2_TEX = 0x20, C2_TEX_SLOTS = 41, C2_SEPTEX = 0x168, C2_SAMP = 0x568, C2_SEP_SLOTS = 128, C2_SIZE = 0xA00 };
_Static_assert(C2_TEX + C2_ROW * C2_TEX_SLOTS == C2_SEPTEX && C2_SEPTEX + C2_ROW * C2_SEP_SLOTS == C2_SAMP && C2_SAMP + C2_ROW * C2_SEP_SLOTS <= C2_SIZE, "c2 tables");
_Static_assert(C2_ROW == 2 * sizeof(uint32_t) && C2_TEX_SLOTS > 32, "c2 rows");

// The upper half of every row must be zero, even for a 64-bit source.
// memcpy also permits stack byte buffers without uint64_t alignment.
static inline void c2_write_row(uint8_t *out, uint64_t handle) {
    const uint32_t row[2] = {(uint32_t)handle, 0};
    memcpy(out, row, sizeof row);
}

static inline void c2_write_bank(uint8_t *restrict out, const uint64_t *tex,
                                 const uint64_t *img, const uint64_t *samp) {
    // Only the head and tail have no rows. Write each table row just once.
    memset(out, 0, C2_TEX);
    for (int r = 0; r < 32; ++r)
        c2_write_row(out + C2_TEX + C2_ROW * r, tex[r]);
    for (int r = 32; r < C2_TEX_SLOTS; ++r) {
        uint64_t image = img[r - 32];
        c2_write_row(out + C2_TEX + C2_ROW * r, image ? image : tex[r]);
    }
    for (int r = 0; r < C2_SEP_SLOTS; ++r)
        c2_write_row(out + C2_SEPTEX + C2_ROW * r, tex[128 + r]);
    for (int r = 0; r < C2_SEP_SLOTS; ++r)
        c2_write_row(out + C2_SAMP + C2_ROW * r, samp[r]);
    const int tail = C2_SAMP + C2_ROW * C2_SEP_SLOTS;
    memset(out + tail, 0, C2_SIZE - tail);
}
