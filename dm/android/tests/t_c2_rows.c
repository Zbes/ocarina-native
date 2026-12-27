// Compare every byte, including padding, with the 0.9 fill. No Vulkan,
// game files or Android headers are required.
#include <stdio.h>
#include "../c2_rows.h"

_Static_assert(C2_SIZE == 0xa00, "driver bank size");
static uint64_t next_handle(void) {
    static uint64_t s = UINT64_C(0x82736bd2aced9347);
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
}

static void reference(uint8_t *out, const uint64_t *tex, const uint64_t *img, const uint64_t *samp) {
    memset(out, 0, 0xa00);
    for (int r = 0; r < 41; ++r) {
        uint32_t low = (uint32_t)(r >= 32 && img[r - 32] ? img[r - 32] : tex[r]);
        memcpy(out + 0x20 + 8 * r, &low, 4);
    }
    for (int r = 0; r < 128; ++r) {
        uint32_t low = (uint32_t)tex[128 + r];
        memcpy(out + 0x168 + 8 * r, &low, 4);
        low = (uint32_t)samp[r];
        memcpy(out + 0x568 + 8 * r, &low, 4);
    }
}

int main(void) {
    uint64_t tex[256], img[9], samp[128];
    _Alignas(8) uint8_t got[C2_SIZE + 24], want[C2_SIZE + 24];
    unsigned count = 0;
    for (unsigned pass = 0; pass < 8; ++pass) {
        for (unsigned mask = 0; mask < 512; ++mask) {
            for (unsigned r = 0; r < 256; ++r) tex[r] = pass ? next_handle() : 0;
            for (unsigned r = 0; r < 128; ++r) samp[r] = pass ? next_handle() : 0;
            for (unsigned r = 0; r < 9; ++r) {
                // A nonzero upper half with a zero low half still owns the slot.
                uint64_t val = pass == 1 ? UINT64_C(1) << 32 : pass == 2 ? UINT64_MAX : next_handle();
                img[r] = (mask & (1u << r)) ? val : 0;
            }
            for (unsigned offset = 8; offset < 16; ++offset) {
                memset(got, 0xa5, sizeof got);
                memset(want, 0xa5, sizeof want);
                reference(want + offset, tex, img, samp);
                c2_write_bank(got + offset, tex, img, samp);
                if (memcmp(got, want, sizeof got)) {
                    fprintf(stderr, "c2 mismatch at pass %u mask %u offset %u\n", pass, mask, offset);
                    return 1;
                }
                ++count;
            }
        }
    }
    printf("PASS: %u byte-exact c2 banks including shared slots, unaligned output and guards\n", count);
    return 0;
}
