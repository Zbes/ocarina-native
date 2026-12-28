#include <assert.h>
#include <stdio.h>
#include "../draw_dynamic.h"

// Independent reference for the old ten per-command checks.
static int all_skipped(uint32_t valid, const dyn_v *a, const dyn_v *b) {
#define SAME(bit, field) ((valid & (bit)) && !memcmp(&a->field, &b->field, sizeof a->field))
    return SAME(BF_VP, v) && SAME(BF_SC, sc) && SAME(BF_BC, bc) &&
           SAME(BF_CM0, cm[0]) && SAME(BF_CM1, cm[1]) &&
           SAME(BF_WM0, wm[0]) && SAME(BF_WM1, wm[1]) &&
           SAME(BF_REF0, ref[0]) && SAME(BF_REF1, ref[1]) && SAME(BF_DB, db);
#undef SAME
}

int main(void) {
    // Use a stream of consecutive draws. The 92-byte stride also exercises
    // unaligned NEON loads. The final draw ends right at the allocation bound.
    dyn_v states[4] = {0};
    for (size_t i = 0; i < sizeof states[0]; i++)
        ((unsigned char *)&states[0])[i] = (unsigned char)(i * 31u);
    for (unsigned i = 1; i < 4; i++) memcpy(&states[i], &states[0], sizeof states[0]);
    for (unsigned i = 0; i < 4; i++) {
        const dyn_v *a = &states[(i + 1) % 4];
        dyn_v *b = &states[i];
        // A new command buffer or pass invalidates the shadow even if all
        // bytes are identical. Pipeline/index/vertex validity is independent.
        for (uint32_t valid = 0; valid < 8192; valid++)
            assert(draw_dynamic_match(valid, a, b) == all_skipped(valid, a, b));
        for (size_t bit = 0; bit < 8 * sizeof *b; bit++) {
            unsigned char *p = (unsigned char *)b + bit / 8;
            *p ^= 1u << (bit % 8);
            assert(!all_skipped(UINT32_MAX, a, b));
            assert(!draw_dynamic_match(UINT32_MAX, a, b));
            *p ^= 1u << (bit % 8);
            assert(draw_dynamic_match(BF_DYNAMIC, a, b));
        }
    }
    // Signed zeros must remain distinct, and NaNs with the same payload
    // compare equal. Never evaluate a floating point value for this decision.
    dyn_v x = {0}, y = {0};
    uint32_t bits = 0x80000000u;
    memcpy(&x.db[2], &bits, sizeof bits);
    assert(!draw_dynamic_match(BF_DYNAMIC, &x, &y));
    bits = 0x7fc00001u;
    memcpy(&x.db[2], &bits, sizeof bits);
    memcpy(&y.db[2], &bits, sizeof bits);
    assert(draw_dynamic_match(BF_DYNAMIC, &x, &y));
    puts("dynamic state shadow: valid masks, single-bit changes and exact float bits passed");
    return 0;
}
